const element = id => document.getElementById(id);
const reportMessage = window.reportMessage = text => element("status").textContent = text;
let engine, audio, playback, dirty = false;
const project = () => JSON.parse(engine.UTF8ToString(engine._project()));
const command = (action, value = 0) => engine._command(action, value);
// Qt keeps its internal focus when an HTML toolbar button takes browser focus.
element("screen").addEventListener("pointerdown", () => {
    element("qt-shadow-container")?.shadowRoot?.querySelector(".qt-window-focus-helper")?.focus({preventScroll:true});
}, true);
const hints = [
    "Select a TAB string and type a fret. Double-click the piano roll to add a note. Drag the divider to resize.",
    "Double-click to add a note. Drag to move it or drag its edge to change its length."
];

function fromMidi(bytes, title) {
    const midi = new Midi(bytes);
    const ticks = value => Math.round(value * 480 / midi.header.ppq);
    let nextId = 1;
    const tracks = midi.tracks.filter(t => t.notes.length).map((t, index) => {
        const controls = [];
        for (const list of Object.values(t.controlChanges))
            for (const cc of list)
                controls.push([ticks(cc.ticks), cc.number, Math.round(cc.value * 127)]);
        for (const bend of t.pitchBends)
            controls.push([ticks(bend.ticks), -1, Math.round(bend.value * 8192)]);
        return {
            name: t.name || "Track " + (index + 1), program: t.instrument.number,
            guitar: t.channel !== 9, drums: t.channel === 9, controls,
            notes: t.notes.map(n => ({
                id: nextId++, tick: ticks(n.ticks), pitch: n.midi,
                length: Math.max(1, ticks(n.durationTicks)), velocity: Math.max(1, Math.round(n.velocity * 127))
            }))
        };
    });
    if (!tracks.length || !midi.header.ppq || ticks(midi.durationTicks) > 2000000 || nextId > 30001)
        throw Error("Choose a MIDI file with 1–30,000 notes and up to 4,166 beats.");
    const bars = [];
    const meters = [...midi.header.timeSignatures];
    const tempos = [...midi.header.tempos];
    let meter = [4, 4], bpm = 120;
    for (let at = 0; at <= ticks(midi.durationTicks - 1);) {
        while (meters.length && ticks(meters[0].ticks) <= at)
            meter = meters.shift().timeSignature;
        let tempo = 0;
        while (tempos.length && ticks(tempos[0].ticks) <= at)
            tempo = Math.round(tempos.shift().bpm);
        if (!at) bpm = tempo || 120;
        if (!(meter[0] > 0 && meter[1] <= 32 && meter[1] > 0)) throw Error("Unsupported meter");
        bars.push([...meter, tempo, 0, false, false]);
        at += meter[0] * 1920 / meter[1];
    }
    return {mt: 1, title, tracks, bars, bpm, nextId};
}

function toMidi(score) {
    const midi = new Midi();
    midi.header.name = score.title;
    let ticks = 0;
    score.bars.forEach(([beats, unit, tempo], index) => {
        if (!index || tempo) midi.header.tempos.push({ticks, bpm: tempo || score.bpm});
        const previous = score.bars[index - 1];
        if (!previous || beats !== previous[0] || unit !== previous[1])
            midi.header.timeSignatures.push({ticks, timeSignature: [beats, unit]});
        ticks += beats * 1920 / unit;
    });
    midi.header.update();
    let channel = 0;
    for (const t of score.tracks) {
        const track = midi.addTrack();
        track.name = t.name;
        if (channel % 16 === 9) channel++;
        track.channel = t.drums ? 9 : channel++ % 16;
        track.instrument.number = t.program;
        for (const n of t.notes)
            track.addNote({midi:n.pitch, ticks:n.tick+n.offset, durationTicks:n.length+n.gate, velocity:n.velocity/127});
        for (const [ticks, number, value] of t.controls) {
            if (number === -1) track.addPitchBend({ticks, value});
            else track.addCC({ticks, number, value:value/127});
        }
    }
    return midi.toArray();
}

function download(midi) {
    const score = project();
    const data = midi ? toMidi(score) : JSON.stringify(score);
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([data], {type:midi ? "audio/midi" : "application/octet-stream"}));
    link.download = (score.title || "Project") + (midi ? ".mid" : ".mt");
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 30000);
    if (!midi) dirty = false;
    reportMessage("Downloading " + link.download);
}

function showProject() {
    const score = project();
    element("title").textContent = score.title;
    element("tempo").textContent = (score.bars[0][2] || score.bpm) + " BPM";
    element("track").replaceChildren(...score.tracks.map((t,i) => new Option(t.name || "Track "+(i+1), i)));
    dirty = false;
    switchView(0);
}

function switchView(view) {
    command(0, view);
    element("staff").setAttribute("aria-pressed", !view);
    element("roll").setAttribute("aria-pressed", !!view);
    showHint(view);
}

function showHint(view) {
    reportMessage(element("draw").getAttribute("aria-pressed") === "true"
        ? "Draw on the piano roll. Drag from an empty cell to draw one note or from a note to erase. Press B to exit."
        : hints[view]);
}
element("draw").onclick = () => {
    const enabled = element("draw").getAttribute("aria-pressed") !== "true";
    element("draw").setAttribute("aria-pressed", enabled);
    command(10, Number(enabled));
    showHint(Number(element("roll").getAttribute("aria-pressed") === "true"));
};
element("grid").onchange = event => command(11, Number(event.target.value));
document.addEventListener("keydown", event => {
    if (!engine || event.key.toLowerCase() !== "b" || event.repeat || event.ctrlKey ||
        event.metaKey || event.altKey || event.shiftKey || event.target.matches("input,textarea")) return;
    event.preventDefault();
    element("draw").click();
}, true);

function tone(output, pitch, velocity, when, length) {
    const oscillator = audio.createOscillator();
    const envelope = audio.createGain();
    oscillator.type = "triangle";
    oscillator.frequency.value = 440 * 2 ** ((pitch-69)/12);
    envelope.gain.setValueAtTime(0, when);
    envelope.gain.linearRampToValueAtTime(velocity/1100, when + .005);
    envelope.gain.exponentialRampToValueAtTime(.0001, when + Math.max(.03,length));
    oscillator.connect(envelope).connect(output);
    oscillator.start(when);
    oscillator.stop(when + length + .04);
}

window.audition = (pitch, velocity) => {
    audio ??= new AudioContext();
    audio.resume();
    tone(audio.destination, pitch, velocity, audio.currentTime, .4);
};

function stop() {
    if (!playback) return;
    clearInterval(playback.timer);
    playback.bus.disconnect();
    playback.clickBus.disconnect();
    playback = null;
    command(5, -1);
    element("play").textContent = "▶ Play";
}

function play() {
    if (playback) return stop();
    audio ??= new AudioContext();
    audio.resume();
    const score = project();
    const bus = audio.createGain();
    bus.connect(audio.destination);
    const clickBus = audio.createGain();
    clickBus.gain.value = element("metronome").getAttribute("aria-pressed") === "true" ? .8 : 0;
    clickBus.connect(audio.destination);
    const clicks = [];
    let tick = 0, seconds = 0, bpm = score.bpm;
    const bars = score.bars.map(([beats, unit, tempo]) => {
        bpm = tempo || bpm;
        const rate = bpm * 8;
        const bar = {tick, seconds, rate};
        for (let beat = 0; beat < beats; beat++)
            clicks.push({time: seconds + beat * 1920 / unit / rate, accent: beat === 0});
        tick += beats * 1920 / unit;
        seconds += beats * 1920 / unit / rate;
        return bar;
    });
    const time = at => {
        const bar = bars.findLast(b => b.tick <= at);
        return bar.seconds + (at-bar.tick)/bar.rate;
    };
    const events = score.tracks.filter(t => !t.mute).flatMap(t => t.notes.map(n => {
        const at = n.tick+n.offset;
        return {start:time(at), end:time(at+n.length+n.gate), note:n};
    })).sort((a,b) => a.start-b.start);
    let index = 0;
    let clickIndex = 0;
    const start = audio.currentTime + .05;
    const update = () => {
        const elapsed = audio.currentTime-start;
        if (elapsed >= seconds) return stop();
        while (clickIndex < clicks.length && clicks[clickIndex].time < elapsed+.2) {
            const click = clicks[clickIndex++];
            const when = start + click.time;
            const oscillator = audio.createOscillator();
            const gain = audio.createGain();
            oscillator.frequency.value = click.accent ? 1800 : 1100;
            gain.gain.setValueAtTime(0, when);
            gain.gain.linearRampToValueAtTime(click.accent ? .32 : .20, when+.002);
            gain.gain.exponentialRampToValueAtTime(.001, when+.06);
            oscillator.connect(gain).connect(clickBus);
            oscillator.start(when);
            oscillator.stop(when+.065);
        }
        while (index < events.length && events[index].start < elapsed+.2) {
            const event = events[index++];
            tone(bus, event.note.pitch, event.note.velocity, start+event.start, event.end-event.start);
        }
        const bar = bars.findLast(b => b.seconds <= elapsed);
        if (bar) command(5, Math.floor(bar.tick+(elapsed-bar.seconds)*bar.rate));
    };
    playback = {bus, clickBus, timer:setInterval(update, 30)};
    element("play").textContent = "■ Stop";
    update();
}

window.scoreChanged = () => {
    dirty = true;
    stop();
};
window.onbeforeunload = event => {
    if (dirty) event.preventDefault();
};
const replaceAllowed = () => !dirty || confirm("Discard unsaved edits and open another score?");
element("study").onclick = () => {
    if (replaceAllowed() && engine._loadProject(-1)) showProject();
};
function openFile(accept) {
    element("file").accept = accept;
    element("file").click();
}
element("open").onclick = () => openFile(".mt");
element("import").onclick = () => openFile(".mid,.midi");
element("file").onchange = async event => {
    const file = event.target.files[0];
    event.target.value = "";
    if (!file || !replaceAllowed()) return;
    try {
        if (file.size > 12000000) throw Error("Choose a file smaller than 12 MB.");
        const midi = /\.midi?$/i.test(file.name);
        window.pendingProject = midi ? JSON.stringify(fromMidi(await file.arrayBuffer(), file.name.replace(/\.midi?$/i,""))) : await file.text();
        if (!engine._loadProject(Number(midi))) throw Error("Invalid or unsupported project.");
        showProject();
    } catch (error) {
        reportMessage("Could not open file. " + error.message);
    } finally {
        delete window.pendingProject;
    }
};
element("save").onclick = () => download(false);
element("export").onclick = () => download(true);
element("play").onclick = play;
element("metronome").onclick = () => {
    const enabled = element("metronome").getAttribute("aria-pressed") !== "true";
    element("metronome").setAttribute("aria-pressed", enabled);
    if (playback) playback.clickBus.gain.value = enabled ? .8 : 0;
};
element("staff").onclick = () => switchView(0);
element("roll").onclick = () => switchView(1);
element("undo").onclick = () => command(1);
element("redo").onclick = () => command(1,1);
element("delete").onclick = () => command(2);
element("track").onchange = event => {
    const edited = dirty;
    command(3,Number(event.target.value));
    dirty = edited;
};
element("bar").onclick = () => command(6);
element("mute").onclick = () => command(9);

const compact = matchMedia("(max-width:950px)");
function setPanel(id, open) {
    element(id).hidden = !open;
    element(id+"Toggle").setAttribute("aria-expanded", open);
}
for (const id of ["tools", "studio"]) {
    element(id+"Toggle").onclick = () => {
        if (compact.matches) setPanel(id === "tools" ? "studio" : "tools", false);
        setPanel(id, element(id).hidden);
    };
    element(id).querySelector("h2 button").onclick = () => setPanel(id, false);
}
function layoutPanels() {
    setPanel("tools", !compact.matches);
    setPanel("studio", !compact.matches);
}
layoutPanels();
compact.addEventListener("change", layoutPanels);
document.addEventListener("keydown", event => {
    if (event.key === "Escape" && compact.matches) layoutPanels();
});

function tool(group, label, title, value, apply) {
    const button = document.createElement("button");
    button.textContent = label;
    button.title = title;
    button.setAttribute("aria-label", title);
    button.value = value;
    button.onclick = apply;
    element(group).append(button);
}
["Whole", "Half", "Quarter", "Eighth", "16th", "32nd", "64th"].forEach((name, index) => {
    const ticks = 1920 >> index;
    const symbol = String.fromCodePoint(index === 0 ? 0xe1d2 : 0xe1d3 + (index - 1)*2);
    tool("duration", symbol, name+" note", ticks, () => command(4, ticks));
});
["ppp","pp","p","mp","mf","f","ff","fff"].forEach((name, index) => {
    const velocity = Math.min(127, 16*(index+1));
    tool("dynamics", name, "Velocity "+velocity, velocity, () => command(8, velocity));
});
const effects = {
    "Hammer-on":"H", "Pull-off":"P", Slide:"↗", Bend:"↱",
    Vibrato:"∿", Staccato:"•", "Palm mute":"P.M.", Harmonic:"◇",
    "Let ring":"L.R.", "Dead note":"×", "Ghost note":"( )", Accent:">",
    "Heavy accent":"^", Trill:"tr", Tapping:"T", Slap:"S",
    Pop:"Pop", "Natural harmonic":"N.H.", "Artificial harmonic":"A.H.", "Tremolo bar":"Bar",
    "Tremolo picking":"///", "Grace note":"Gr", "Fade in":"<", "Clear effect":"Clear effect"
};
for (const [name, mark] of Object.entries(effects)) {
    const effect = name === "Clear effect" ? "" : name;
    tool("effects", mark, name, effect, event => {
        window.selectedTechnique = event.currentTarget.getAttribute("aria-pressed") === "true" ? "" : effect;
        command(7);
    });
}
window.syncTools = (part, muted, count, length, velocity, technique) => {
    element("track").value = part;
    element("mute").setAttribute("aria-pressed", Boolean(muted));
    element("mute").textContent = muted ? "Unmute track" : "Mute track";
    for (const [group, value] of [["duration",length], ["dynamics",velocity], ["effects",technique]]) {
        for (const button of element(group).children) {
            if (group === "effects") button.disabled = !count;
            if (button.value) button.setAttribute("aria-pressed", button.value === String(value));
        }
    }
    element("selection").textContent = count ? (technique || (count === 1 ? "1 note selected" : count+" notes selected"))
                                             : "Select a note to apply an effect.";
};

async function init() {
    try {
        engine = await qtLoad({qt:{
            entryFunction:window.editor_entry,
            containerElements:[element("screen")],
            onExit:() => reportMessage("Editor closed. Refresh to restart.")
        }});
        new ResizeObserver(() => engine.qtResizeContainerElement(element("screen"))).observe(element("screen"));
        showProject();
        document.body.classList.remove("busy");
        element("loading").hidden = true;
    } catch (error) {
        console.error(error);
        element("loading").textContent = "Could not load the editor. Refresh to retry.";
    }
}
init();
