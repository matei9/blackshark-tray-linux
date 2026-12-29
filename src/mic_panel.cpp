#include "mic_panel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

constexpr std::array eqChoices{
    mic::Eq{0, 0, 0, 0, 0}, mic::Eq{3, 1, -1, 0, -1},
    mic::Eq{1, -2, 0, 3, 1}, mic::Eq{-3, -2, 0, 3, 2},
};

QLabel *caption(const QString &text, const char *kind = "muted")
{
    auto *label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setObjectName(kind);
    label->setWordWrap(true);
    return label;
}

QVBoxLayout *section(QVBoxLayout *parent)
{
    auto *frame = new QFrame;
    frame->setObjectName("card");
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(17, 11, 17, 11);
    layout->setSpacing(6);
    parent->addWidget(frame);
    return layout;
}

QSpinBox *number(int min, int max, const QString &suffix = {})
{
    auto *box = new QSpinBox;
    box->setRange(min, max);
    box->setSuffix(suffix);
    box->setKeyboardTracking(false);
    box->setFixedHeight(31);
    return box;
}
}

MicPanel::MicPanel(QSettings &preferences, QWidget *parent) : QWidget(parent), settings(preferences)
{
    auto *body = new QVBoxLayout(this);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(9);

    auto *input = section(body);
    auto *inputTitle = new QHBoxLayout;
    inputTitle->addWidget(caption("Microphone input", "section"));
    inputTitle->addStretch();
    mute = new QCheckBox("Mute in Linux");
    mute->setEnabled(false);
    inputTitle->addWidget(mute);
    input->addLayout(inputTitle);
    auto *gain = new QHBoxLayout;
    auto *volumeLabel = caption("Input volume");
    gain->addWidget(volumeLabel);
    volume = new QSlider(Qt::Horizontal);
    volume->setObjectName("micVolumeSlider");
    volume->setRange(0, 150);
    volume->setTracking(false);
    volume->setEnabled(false);
    volume->setAccessibleName("BlackShark input volume");
    gain->addWidget(volume, 1);
    volumeInput = number(-1, 150, "%");
    volumeInput->setObjectName("micVolumeInput");
    volumeInput->setSpecialValueText("—");
    volumeInput->setValue(-1);
    volumeInput->setEnabled(false);
    volumeInput->setMinimumWidth(77);
    volumeInput->setAlignment(Qt::AlignRight);
    volumeInput->setAccessibleName("BlackShark input volume percentage");
    volumeInput->setToolTip("Type an input volume from 0 to 150% and press Enter.");
    volumeLabel->setBuddy(volumeInput);
    gain->addWidget(volumeInput);
    input->addLayout(gain);
    physicalMute = caption("Headset mute button: unavailable");
    input->addWidget(physicalMute);
    connect(volume, &QSlider::sliderMoved, this, [this](int percent) {
        const QSignalBlocker block(volumeInput);
        volumeInput->setValue(percent);
    });
    connect(volume, &QSlider::valueChanged, this, &MicPanel::commitVolume);
    connect(volumeInput, &QSpinBox::valueChanged, this, &MicPanel::commitVolume);
    connect(mute, &QCheckBox::clicked, this, [this](bool muted) {
        emit changeMute(audioStatus.target, muted);
    });

    auto *fx = section(body);
    auto *fxTitle = new QHBoxLayout;
    fxTitle->addWidget(caption("Voice effects", "section"));
    fxTitle->addStretch();
    processing = new QCheckBox("Use processed microphone");
    fxTitle->addWidget(processing);
    fx->addLayout(fxTitle);
    route = caption("Checking the BlackShark input…");
    fx->addWidget(route);
    auto *controls = new QGridLayout;
    denoise = number(0, 100, "%");
    clarity = number(0, 100, "%");
    normalize = number(0, 100, "%");
    gate = number(-90, -30, " dBFS");
    gate->setSpecialValueText("Off");
    auto addFx = [controls](int row, int col, const QString &name, QSpinBox *box, const QString &tip) {
        auto *text = caption(name);
        text->setBuddy(box);
        box->setAccessibleName(name);
        box->setToolTip(tip);
        controls->addWidget(text, row, col);
        controls->addWidget(box, row, col + 1);
    };
    addFx(0, 0, "Noise cancellation", denoise, "RNNoise suppresses background noise. Lower it if words sound clipped.");
    addFx(0, 3, "Vocal clarity", clarity, "Cuts rumble and gives speech more presence.");
    addFx(1, 0, "Volume normalization", normalize, "Evens out loud and soft speech.");
    addFx(1, 3, "Voice gate", gate, "Reduces signal below this level. Leave Off if it cuts quiet words.");
    controls->setColumnStretch(2, 1);
    fx->addLayout(controls);

    auto *eqTitle = new QHBoxLayout;
    eqTitle->addWidget(caption("Microphone equalizer"));
    eqTitle->addStretch();
    eqPreset = new QComboBox;
    eqPreset->setAccessibleName("Microphone EQ preset");
    eqPreset->addItems({"Flat", "Warm", "Broadcast", "Crisp", "Custom"});
    eqTitle->addWidget(eqPreset);
    fx->addLayout(eqTitle);
    auto *bands = new QGridLayout;
    for (size_t i = 0; i < eq.size(); ++i) {
        const auto frequency = QString::number(mic::eqFrequencies[i]) + " Hz";
        auto *text = caption(frequency);
        eq[i] = number(-9, 9, " dB");
        text->setBuddy(eq[i]);
        eq[i]->setAccessibleName(frequency + " microphone EQ gain");
        bands->addWidget(text, 0, int(i));
        bands->addWidget(eq[i], 1, int(i));
        connect(eq[i], &QSpinBox::valueChanged, this, [this] {
            const auto current = effects().eq;
            const auto match = std::find(eqChoices.begin(), eqChoices.end(), current);
            eqPreset->setCurrentIndex(int(match - eqChoices.begin()));
            updateDirty();
        });
    }
    connect(eqPreset, &QComboBox::activated, this, [this](int index) {
        if (index >= 0 && index < int(eqChoices.size())) showEq(eqChoices[size_t(index)]);
        updateDirty();
    });
    fx->addLayout(bands);
    auto *action = new QHBoxLayout;
    action->addWidget(caption("Linux effects · Select BlackShark Mic (Processed) in apps with their own input setting."), 1);
    apply = new QPushButton("Apply mic effects");
    apply->setObjectName("primary");
    action->addWidget(apply);
    fx->addLayout(action);
    connect(apply, &QPushButton::clicked, this, &MicPanel::applyEffects);
    connect(processing, &QCheckBox::toggled, this, &MicPanel::updateDirty);
    for (const auto *box : {denoise, clarity, normalize, gate})
        connect(box, &QSpinBox::valueChanged, this, &MicPanel::updateDirty);

    auto *monitoring = section(body);
    monitoring->addWidget(caption("Mic monitoring", "section"));
    auto *sidetoneRow = new QHBoxLayout;
    sidetone = new QCheckBox("Sidetone");
    sidetoneRow->addWidget(sidetone);
    sidetoneRow->addStretch();
    sidetoneLevel = number(0, 15);
    sidetoneLevel->setAccessibleName("Hardware sidetone level");
    sidetoneRow->addWidget(caption("Level"));
    sidetoneRow->addWidget(sidetoneLevel);
    saveSidetoneLevel = new QPushButton("Set");
    sidetoneRow->addWidget(saveSidetoneLevel);
    monitoring->addLayout(sidetoneRow);
    monitoring->addWidget(caption("Hear your raw mic in the headset. This does not change what other people hear."));
    connect(sidetone, &QCheckBox::clicked, this, [this](bool on) {
        emit changeDeviceControl(headset::Control::Sidetone, on ? 1 : 0);
    });
    connect(saveSidetoneLevel, &QPushButton::clicked, this, [this] {
        emit changeDeviceControl(headset::Control::SidetoneLevel, sidetoneLevel->value());
    });
}

mic::Effects MicPanel::effects() const
{
    mic::Effects result{denoise->value(), clarity->value(), normalize->value(), gate->value()};
    for (size_t i = 0; i < eq.size(); ++i) result.eq[i] = eq[i]->value();
    return result;
}

void MicPanel::showEq(const mic::Eq &curve)
{
    for (size_t i = 0; i < eq.size(); ++i) {
        const QSignalBlocker block(eq[i]);
        eq[i]->setValue(curve[i]);
    }
    const auto match = std::find(eqChoices.begin(), eqChoices.end(), curve);
    eqPreset->setCurrentIndex(int(match - eqChoices.begin()));
}

void MicPanel::loadEffects()
{
    settings.beginGroup("microphone");
    denoise->setValue(settings.value("denoise", 65).toInt());
    clarity->setValue(settings.value("clarity", 50).toInt());
    normalize->setValue(settings.value("normalize", 0).toInt());
    gate->setValue(settings.value("gate", -90).toInt());
    mic::Eq curve{};
    for (size_t i = 0; i < curve.size(); ++i) curve[i] = qBound(-9, settings.value("eq" + QString::number(i), 0).toInt(), 9);
    showEq(curve);
    processing->setChecked(settings.value("enabled", false).toBool());
    settings.endGroup();
    saved = effects();
    savedEnabled = processing->isChecked();
    updateDirty();
    emit configureEffects(savedEnabled, saved);
}

void MicPanel::applyEffects()
{
    saved = effects();
    savedEnabled = processing->isChecked();
    settings.beginGroup("microphone");
    settings.setValue("enabled", savedEnabled);
    settings.setValue("denoise", saved.denoise);
    settings.setValue("clarity", saved.clarity);
    settings.setValue("normalize", saved.normalize);
    settings.setValue("gate", saved.gate);
    for (size_t i = 0; i < saved.eq.size(); ++i) settings.setValue("eq" + QString::number(i), saved.eq[i]);
    settings.endGroup();
    updateDirty();
    emit configureEffects(savedEnabled, saved);
}

void MicPanel::updateDirty()
{
    apply->setEnabled(savedEnabled != processing->isChecked() || saved != effects());
}

void MicPanel::commitVolume(int percent)
{
    if (audioStatus.target.isEmpty() || percent < 0) return;
    const QSignalBlocker quietSlider(volume), quietInput(volumeInput);
    volume->setValue(percent);
    volumeInput->setValue(percent);
    if (percent != audioStatus.volume) emit changeVolume(audioStatus.target, percent);
}

void MicPanel::renderAudio(const mic::Status &state)
{
    if (!state.message.isEmpty()) route->setText(state.message);
    audioStatus = state;
    const QSignalBlocker quietSlider(volume), quietInput(volumeInput);
    mute->setEnabled(state.muted >= 0);
    mute->setChecked(state.muted > 0);
    const bool available = state.volume >= 0;
    volume->setEnabled(available);
    volumeInput->setEnabled(available);
    const auto *editor = volumeInput->findChild<QLineEdit *>();
    const bool typing = volumeInput->hasFocus() && editor && editor->isModified();
    if (!available || (!volume->isSliderDown() && !typing)) {
        volume->setValue(qMax(0, state.volume));
        volumeInput->setMinimum(available ? 0 : -1);
        volumeInput->setSpecialValueText(available ? QString() : QString("—"));
        volumeInput->setValue(available ? state.volume : -1);
    }
}

void MicPanel::renderDevice(const headset::Status &state, bool mayWrite)
{
    physicalMute->setText(!state.micMuted ? "Headset mute button: unavailable"
        : (*state.micMuted ? "Headset mute button: muted" : "Headset mute button: unmuted"));
    sidetone->setEnabled(mayWrite && state.sidetone.has_value());
    sidetone->setChecked(state.sidetone.value_or(0) != 0);
    sidetoneLevel->setEnabled(mayWrite && state.sidetoneLevel.has_value());
    saveSidetoneLevel->setEnabled(sidetoneLevel->isEnabled());
    if (state.sidetoneLevel != observedSidetone) {
        observedSidetone = state.sidetoneLevel;
        if (observedSidetone) sidetoneLevel->setValue(*observedSidetone);
    }
}
