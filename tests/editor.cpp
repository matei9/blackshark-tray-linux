#include "eq_editor.h"
#include "mic_panel.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>

namespace {
void check(bool passed, const char *message)
{
    if (passed) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}

void micVolume()
{
    QTemporaryDir settingsDir;
    check(settingsDir.isValid(), "Could not isolate microphone panel settings.");
    QSettings settings(settingsDir.filePath("mic.ini"), QSettings::IniFormat);
    MicPanel panel(settings);
    panel.show();
    QCoreApplication::processEvents();
    auto *input = panel.findChild<QSpinBox *>("micVolumeInput");
    auto *slider = panel.findChild<QSlider *>("micVolumeSlider");
    check(input && slider && !input->isEnabled(), "Volume input should be disabled without a microphone.");
    auto *editor = input->findChild<QLineEdit *>();
    check(editor, "The microphone percentage needs an editable text field.");

    int changes = 0, last = -1;
    QObject::connect(&panel, &MicPanel::changeVolume, &panel, [&](const QString &target, int percent) {
        check(target == "test-input", "Mic volume targeted the wrong source.");
        ++changes;
        last = percent;
    });
    panel.renderAudio({"Mic connected", "test-input", 50, 0});
    check(input->isEnabled() && input->text() == "50%" && slider->value() == 50 && changes == 0,
        "Reading microphone volume must update both controls without writing to the source.");

    input->setFocus();
    input->selectAll();
    const auto type = [editor](int key, const QString &text = {}) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text);
        QCoreApplication::sendEvent(editor, &event);
    };
    type(Qt::Key_7, "7");
    panel.renderAudio({"Mic connected", "test-input", 50, 1});
    type(Qt::Key_3, "3");
    check(changes == 0, "An incomplete volume value should not be sent.");
    type(Qt::Key_Return);
    check(changes == 1 && last == 73 && slider->value() == 73 && input->text() == "73%",
        "Typing a microphone percentage must send one update on Enter and move the slider.");
    slider->setValue(42);
    check(changes == 2 && last == 42 && input->text() == "42%",
        "Moving the slider must also update the editable percentage.");
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    EqEditor editor;
    editor.resize(620, 245);
    editor.show();
    app.processEvents();
    const auto gains = editor.findChildren<QSpinBox *>();
    check(gains.size() == 10, "Expected ten editable EQ bands.");
    check(!gains[0]->isEnabled() && gains[0]->text() == "–", "Offline EQ should not show invented gain values.");

    int edits = 0;
    headset::Curve lastEdit{};
    QObject::connect(&editor, &EqEditor::curveEdited, &editor, [&](const headset::Curve &curve) {
        ++edits;
        lastEdit = curve;
    });
    const headset::Curve stored{-2, 0, 1, 3, 2, 2, -2, 0, 3, 4};
    editor.showCurve(stored);
    editor.setEditable(true);
    check(gains[0]->value() == -2 && gains[9]->value() == 4 && edits == 0,
        "Reading a curve from the headset must not create an edit.");
    gains[9]->setValue(-9);
    check(edits == 1 && lastEdit[9] == -9 && lastEdit[0] == -2,
        "Changing a gain field did not edit the intended band.");

    auto *graph = editor.findChild<QWidget *>();
    const QPointF p(44, 14);
    QMouseEvent press(QEvent::MouseButtonPress, p, p, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(graph, &press);
    check(edits == 2 && lastEdit[0] == 6 && gains[0]->value() == 6,
        "Dragging the graph did not update the first band and its gain field.");
    micVolume();
}
