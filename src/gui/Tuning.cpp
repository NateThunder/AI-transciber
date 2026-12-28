#include "Tuning.h"
#include "Transport.h"
#include <QtWidgets>

namespace mt
{
bool editTuning(QWidget *parent, Track &track, Transport &transport, bool create)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(create ? "Add track" : "Instrument and tuning");
    auto layout = new QVBoxLayout(&dialog);
    auto grid = new QGridLayout;
    layout->addLayout(grid);
    auto field = [&](int row, int col, QString title, QWidget *widget) {
        grid->addWidget(new QLabel(title), row, col);
        grid->addWidget(widget, row, col + 1);
    };
    auto spin = [](int min, int max, int value) {
        auto box = new QSpinBox;
        box->setRange(min, max);
        box->setValue(value);
        return box;
    };
    auto name = new QLineEdit(track.name);
    auto type = new QComboBox;
    type->addItems({"Guitar", "Bass", "Melodic MIDI", "Drums"});
    type->setCurrentIndex(track.guitar ? int(track.bass) : track.drums ? 3 : 2);
    static constexpr const char *sounds[] = {
        "Acoustic grand piano", "Bright acoustic piano", "Electric grand piano", "Honky-tonk piano",
        "Electric piano 1", "Electric piano 2", "Harpsichord", "Clavinet",
        "Celesta", "Glockenspiel", "Music box", "Vibraphone",
        "Marimba", "Xylophone", "Tubular bells", "Dulcimer",
        "Drawbar organ", "Percussive organ", "Rock organ", "Church organ",
        "Reed organ", "Accordion", "Harmonica", "Tango accordion",
        "Nylon-string guitar", "Steel-string guitar", "Jazz electric guitar", "Clean electric guitar",
        "Muted electric guitar", "Overdriven guitar", "Distortion guitar", "Guitar harmonics",
        "Acoustic bass", "Fingered electric bass", "Picked electric bass", "Fretless bass",
        "Slap bass 1", "Slap bass 2", "Synth bass 1", "Synth bass 2",
        "Violin", "Viola", "Cello", "Contrabass",
        "Tremolo strings", "Pizzicato strings", "Orchestral harp", "Timpani",
        "String ensemble 1", "String ensemble 2", "Synth strings 1", "Synth strings 2",
        "Choir aahs", "Voice oohs", "Synth voice", "Orchestra hit",
        "Trumpet", "Trombone", "Tuba", "Muted trumpet",
        "French horn", "Brass section", "Synth brass 1", "Synth brass 2",
        "Soprano sax", "Alto sax", "Tenor sax", "Baritone sax",
        "Oboe", "English horn", "Bassoon", "Clarinet",
        "Piccolo", "Flute", "Recorder", "Pan flute",
        "Blown bottle", "Shakuhachi", "Whistle", "Ocarina",
        "Square lead", "Sawtooth lead", "Calliope lead", "Chiff lead",
        "Charang lead", "Voice lead", "Fifths lead", "Bass and lead",
        "New age pad", "Warm pad", "Polysynth pad", "Choir pad",
        "Bowed pad", "Metallic pad", "Halo pad", "Sweep pad",
        "Rain FX", "Soundtrack FX", "Crystal FX", "Atmosphere FX",
        "Brightness FX", "Goblins FX", "Echoes FX", "Sci-fi FX",
        "Sitar", "Banjo", "Shamisen", "Koto",
        "Kalimba", "Bagpipe", "Fiddle", "Shanai",
        "Tinkle bell", "Agogo", "Steel drums", "Woodblock",
        "Taiko drum", "Melodic tom", "Synth drum", "Reverse cymbal",
        "Guitar fret noise", "Breath noise", "Seashore", "Bird tweet",
        "Telephone ring", "Helicopter", "Applause", "Gunshot",
    };
    static_assert(std::size(sounds) == 128);
    auto program = new QComboBox;
    program->setObjectName("midiProgram");
    program->setMaxVisibleItems(16);
    for (auto sound : sounds)
        program->addItem(QString("%1 (%2)").arg(sound).arg(program->count()));
    program->setCurrentIndex(qBound(0, track.program, 127));
    program->setToolTip("Playback sound (MIDI program 0-127)");
    field(0, 0, "Track", name);
    field(0, 2, "Instrument", type);
    field(0, 4, "Sound", program);

    auto panel = new QWidget;
    layout->addWidget(panel);
    auto controls = new QGridLayout(panel);
    controls->setContentsMargins(0, 6, 0, 6);
    auto count = spin(1, maxStrings, track.strings());
    count->setSuffix(" strings");
    auto library = new QComboBox;
    auto flats = new QComboBox;
    flats->addItems({"Sharps", "Flats"});
    flats->setCurrentIndex(track.flats);
    auto all = new QPushButton("Play all");
    controls->addWidget(count, 0, 0);
    controls->addWidget(library, 0, 1, 1, 3);
    controls->addWidget(flats, 0, 4);
    controls->addWidget(all, 0, 5);
    auto summary = new QLabel;
    controls->addWidget(summary, 1, 0, 1, 6);
    auto capo = spin(0, 24, track.capo);
    auto partial = spin(0, 24, track.partialCapo);
    for (auto box : {capo, partial})
        box->setSpecialValueText("None");
    auto low = spin(0, 36, track.low);
    auto high = spin(1, 36, track.high);
    controls->addWidget(new QLabel("Full capo"), 2, 0);
    controls->addWidget(capo, 2, 1);
    controls->addWidget(new QLabel("Partial capo"), 2, 2);
    controls->addWidget(partial, 2, 3);
    controls->addWidget(low, 2, 4);
    controls->addWidget(high, 2, 5);
    low->setPrefix("Min fret ");
    high->setPrefix("Max fret ");

    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto rows = new QWidget;
    auto strings = new QGridLayout(rows);
    scroll->setWidget(rows);
    controls->addWidget(scroll, 3, 0, 1, 6);
    auto label = new QLineEdit(track.tuningLabel);
    label->setPlaceholderText("Tuning label");
    auto visible = new QCheckBox("Show on score");
    visible->setChecked(track.showTuning);
    auto save = new QPushButton("Save preset");
    controls->addWidget(label, 4, 0, 1, 3);
    controls->addWidget(visible, 4, 3, 1, 2);
    controls->addWidget(save, 4, 5);

    QVector<QComboBox *> pitches;
    QVector<QCheckBox *> capped;
    QVector<QLabel *> sounding;
    QTimer timer;
    int next = 0;
    auto collect = [&] {
        Track result = track;
        result.name = name->text();
        result.program = program->currentIndex();
        result.guitar = type->currentIndex() < 2;
        result.bass = type->currentIndex() == 1;
        result.drums = type->currentIndex() == 3;
        result.low = low->value();
        result.high = high->value();
        result.capo = capo->value();
        result.partialCapo = partial->value();
        result.partialMask = 0;
        result.tuning.clear();
        for (int i = 0; i < count->value(); ++i)
        {
            result.tuning << pitches[i]->currentIndex();
            if (capped[i]->isChecked())
                result.partialMask |= 1 << i;
        }
        result.tuningLabel = label->text().trimmed();
        result.showTuning = visible->isChecked();
        result.flats = flats->currentIndex() == 1;
        return result;
    };
    auto refresh = [&] {
        timer.stop();
        auto t = collect();
        panel->setVisible(t.guitar);
        auto order = t.tuning;
        std::reverse(order.begin(), order.end());
        summary->setText("Low to high     " + pitchList(order, t.flats));
        for (int i = 0; i < maxStrings; ++i)
        {
            for (int col = 0; col < 5; ++col)
                strings->itemAtPosition(i, col)->widget()->setVisible(i < t.strings());
            if (i < t.strings())
                sounding[i]->setText("Sounds " + pitchName(t.openPitch(i), t.flats));
        }
    };
    auto play = [&](int i) {
        auto t = collect();
        int pitch = t.openPitch(i);
        if (pitch <= 127)
            transport.audition(pitch, t.program);
    };
    auto custom = [&] {
        if (library->currentIndex() > 0)
            label->clear();
        library->setCurrentIndex(0);
        refresh();
    };
    for (int i = 0; i < maxStrings; ++i)
    {
        auto pitch = new QComboBox;
        for (int p = 0; p <= 127; ++p)
            pitch->addItem(pitchName(p, track.flats));
        pitch->setCurrentIndex(i < track.strings() ? track.tuning[i] : qMax(0, pitches.last()->currentIndex() - 5));
        pitches << pitch;
        auto cap = new QCheckBox("Partial");
        cap->setChecked(track.partialMask & (1 << i));
        capped << cap;
        sounding << new QLabel;
        auto button = new QPushButton("Play");
        strings->addWidget(new QLabel(QString("String %1").arg(i + 1)), i, 0);
        strings->addWidget(pitch, i, 1);
        strings->addWidget(cap, i, 2);
        strings->addWidget(sounding.last(), i, 3);
        strings->addWidget(button, i, 4);
        QObject::connect(pitch, &QComboBox::activated, &dialog, custom);
        QObject::connect(cap, &QCheckBox::toggled, &dialog, refresh);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, i] { timer.stop(); play(i); });
    }
    strings->setRowStretch(maxStrings, 1);
    QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
        play(--next);
        if (!next)
            timer.stop();
    });
    QObject::connect(all, &QPushButton::clicked, &dialog, [&] {
        next = count->value();
        timer.start(360);
    });
    QObject::connect(flats, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        for (auto pitch : pitches)
            for (int p = 0; p <= 127; ++p)
                pitch->setItemText(p, pitchName(p, index));
        refresh();
    });
    for (auto box : {partial, capo})
        QObject::connect(box, &QSpinBox::valueChanged, &dialog, refresh);
    auto list = presets();
    auto populate = [&] {
        library->clear();
        library->addItem("Custom");
        auto current = collect();
        for (int i = 0; i < list.size(); ++i)
        {
            const auto &preset = list[i];
            if (preset.bass != current.bass)
                continue;
            library->addItem(QString("%1 strings   /   %2").arg(preset.pitches.size()).arg(preset.name), i);
            if (preset.pitches == current.tuning && (library->currentIndex() == 0 || preset.name == current.tuningLabel))
                library->setCurrentIndex(library->count() - 1);
        }
    };
    auto apply = [&](int index) {
        if (index <= 0)
            return;
        const auto &preset = list[library->itemData(index).toInt()];
        QSignalBlocker block(count);
        count->setValue(preset.pitches.size());
        for (int i = 0; i < count->value(); ++i)
            pitches[i]->setCurrentIndex(preset.pitches[i]);
        label->setText(preset.name);
        refresh();
    };
    QObject::connect(count, &QSpinBox::valueChanged, &dialog, custom);
    QObject::connect(library, &QComboBox::activated, &dialog, apply);
    QObject::connect(type, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        if (index < 2)
        {
            program->setCurrentIndex(index ? 33 : 24);
            populate();
            library->setCurrentIndex(1);
            apply(1);
        }
        refresh();
    });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        auto t = collect();
        if (t.tuningLabel.isEmpty() || std::any_of(list.cbegin(), list.cend(), [&](const Preset &preset) {
                return preset.bass == t.bass && preset.name.compare(t.tuningLabel, Qt::CaseInsensitive) == 0;
            }))
        {
            QMessageBox::warning(&dialog, "Preset", "Enter a unique tuning label.");
            return;
        }
        QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor");
        auto saved = settings.value("tunings").toList();
        QVariantList values;
        for (int p : t.tuning)
            values << p;
        saved << QVariantMap{{"name", t.tuningLabel}, {"pitches", values}, {"bass", t.bass}};
        settings.setValue("tunings", saved);
        list = presets();
        populate();
    });
    populate();
    refresh();
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto accept = [&](bool keep) {
        auto t = collect();
        Score check;
        check.tracks = {t};
        check.tracks.first().notes.clear();
        auto error = check.validate();
        if (error.isEmpty())
            error = t.retune(track, keep);
        if (!error.isEmpty())
        {
            QMessageBox::warning(&dialog, "Tuning", error);
            return;
        }
        track = std::move(t);
        dialog.accept();
    };
    auto adjust = buttons->addButton(create ? "Add track" : "Adjust fingering", QDialogButtonBox::AcceptRole);
    adjust->setDefault(true);
    QObject::connect(adjust, &QPushButton::clicked, &dialog, [&] { accept(false); });
    if (!create)
    {
        auto keep = buttons->addButton("Keep fingering", QDialogButtonBox::ActionRole);
        QObject::connect(keep, &QPushButton::clicked, &dialog, [&] { accept(true); });
        QObject::connect(type, &QComboBox::currentIndexChanged, keep, [keep](int i) { keep->setVisible(i < 2); });
        keep->setVisible(track.guitar);
    }
    dialog.resize(680, qMin(620, dialog.screen()->availableGeometry().height() - 60));
    transport.stop();
    bool accepted = dialog.exec() == QDialog::Accepted;
    transport.stop();
    return accepted;
}
} // namespace mt
