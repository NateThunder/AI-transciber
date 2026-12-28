let recording, mixing = false;
function resetRecording() {
    recording = null;
    element("original").checked = false;
    element("original").disabled = true;
}
element("audioFile").onchange = async event=>{
    const file = event.target.files[0], id = projectId;
    event.target.value = "";
    if (!file) return;
    stop();
    audio ??= new AudioContext();
    try {
        const buffer = await audio.decodeAudioData(await file.arrayBuffer());
        if (id!==projectId) return;
        recording = buffer;
        element("original").disabled = false;
        element("original").checked = true;
        reportMessage("Attached "+file.name+" for this session. Reattach the recording after reopening.");
    } catch { reportMessage("Could not decode this recording."); }
};
element("original").onchange = ()=>stop();
function toggleMute(index) {
    mixing = true;
    try { command(12,index); } finally { mixing = false; }
    if (playback) {
        playback.tracks[index].mute = project().tracks[index].mute;
        levels();
    }
}
let mix = [], synth, loadingSound, generation = 0;
const pressed = id => element(id).getAttribute("aria-pressed")==="true";
function soundingPitch(t,n) {
    if (n.harmonic || !/harmonic/i.test(n.technique)) return n.pitch;
    const open = t.tuning[n.string]+Math.max(t.capo,t.partialMask&(1<<n.string)?t.partialCapo:0);
    const interval = {12:12,7:19,19:19,5:24,24:24,4:28,9:28,16:28,3:31}[n.pitch-open];
    return Math.min(127,n.technique.includes("Natural harmonic") && interval ? open+interval : n.pitch+12);
}
async function samples() {
    audio ??= new AudioContext();
    await audio.resume();
    if (!loadingSound) loadingSound = (async ()=>{
        element("sound").textContent = "Loading instrument samples…";
        const [{WorkletSynthesizer},bank] = await Promise.all([
            import("./synth.js"),fetch("default.sf3").then(r=>{if(!r.ok) throw Error("SoundFont unavailable");return r.arrayBuffer();}),
            audio.audioWorklet.addModule("./spessasynth_processor.min.js")
        ]);
        const player = new WorkletSynthesizer(audio);
        player.connect(audio.destination);
        await player.soundBankManager.addSoundBank(bank,"GeneralUser");
        await player.isReady;
        element("sound").textContent = "GeneralUser GS · 128 instruments";
        return synth = player;
    })().catch(error=>{ loadingSound = null; element("sound").textContent = "Samples unavailable. Retry playback."; throw error; });
    return loadingSound;
}
function channel(i) { return i + Math.floor(i/15) + (i%15>=9?1:0); }
function levels() {
    if (!synth || !playback) return;
    const solo = mix.some(m=>m.solo);
    mix.forEach((m,i)=>{
        const ch = channel(i);
        synth.controllerChange(ch,7,playback.tracks[i].mute || (solo&&!m.solo) ? 0 : m.volume);
        synth.controllerChange(ch,10,m.pan);
    });
}
function refreshMixer() {
    const score = project(), active = state();
    element("title").textContent = score.title;
    element("tempo").textContent = (score.bars[0][2] || score.bpm)+" BPM";
    element("track").replaceChildren(...score.tracks.map((t,i)=>new Option(t.name||"Track "+(i+1),i)));
    element("track").value = active.part;
    element("undo").disabled = !active.undo;
    element("redo").disabled = !active.redo;
    mix = score.tracks.map((_,i)=>mix[i] || {volume:100,pan:64,solo:false});
    element("mixer").replaceChildren(...score.tracks.map((t,i)=>{
        const row = document.createElement("section");
        if (i===active.part) row.className = "active";
        row.innerHTML = '<button class="trackName"></button><div class="pair"><button>Mute</button><button>Solo</button></div>';
        const [name,mute,solo] = row.querySelectorAll("button");
        name.textContent = (i+1)+"   "+t.name;
        name.onclick = ()=>{ command(3,i);refreshMixer(); };
        mute.setAttribute("aria-pressed",t.mute);
        mute.onclick = ()=>toggleMute(i);
        solo.setAttribute("aria-pressed",mix[i].solo);
        solo.onclick = ()=>{
            mix[i].solo = !mix[i].solo;
            solo.setAttribute("aria-pressed",mix[i].solo);
            levels(); scheduleSave();
        };
        for (const [id,title] of [["volume","Volume"],["pan","Pan"]]) {
            const label = document.createElement("label");
            label.innerHTML = title+'<output></output><input type="range" min="0" max="127">';
            const control = label.querySelector("input"), out = label.querySelector("output");
            control.value = mix[i][id];
            const update = ()=>out.value = id==="pan" ? +control.value-64 : control.value;
            update();
            control.oninput = ()=>{ mix[i][id] = +control.value; update(); levels(); scheduleSave(); };
            row.append(label);
        }
        return row;
    }));
}
window.audition = async (pitch,velocity)=>{
    if (playback) return;
    try {
        const token = generation;
        const player = await samples();
        if (token!==generation || playback) return;
        const t = current();
        player.programChange(0,t.program);
        player.controllerChange(0,7,100);
        player.noteOn(0,pitch,velocity);
        player.noteOff(0,pitch,{time:player.currentTime+.4});
    } catch (error) { reportMessage(error.message); }
};
function stop() {
    generation++;
    if (!playback) return;
    clearInterval(playback.timer);
    playback.source?.stop();
    playback.clickBus.disconnect();
    synth?.stopAll(true);
    playback = null;
    command(5,-1);
    element("play").textContent = "▶ Play";
}
function schedule(score,fromCursor) {
    const cursor = state(), written = element("written").checked, speed = +element("speed").value/100;
    const ids = new Set(cursor.ids);
    const selected = pressed("loop") ? score.tracks[cursor.part].notes.filter(n=>ids.has(n.id)) : [];
    const from = selected.length ? Math.min(...selected.map(n=>n.tick)) : fromCursor ? cursor.tick : 0;
    const end = selected.length ? Math.max(...selected.map(n=>n.tick+n.length)) : Infinity;
    const spans = edit("timeline",{value:from}).spans;
    const events = [], bars = [];
    let duration = 0;
    const tracks = score.tracks.map((t,i)=>{
        const ch = channel(i), items = [];
        for (const n of t.notes) {
            const at = n.tick+(written?0:n.offset);
            items.push({at,n,off:at+n.length+(written?0:n.gate)});
        }
        for (const [at,cc,value] of t.controls) items.push({at,cc,value});
        return {ch,t,items:items.sort((a,b)=>a.at-b.at)};
    });
    for (const [first,last,bpm,ms,until,index] of spans) {
        if (first>=end) break;
        const start = ms/1000/speed, rate = bpm*8*speed, limit = Math.min(last,end);
        bars.push({first,start,rate});
        duration = start+(limit-first)/rate;
        const step = 1920/score.bars[index][1];
        const origin = last-score.bars[index][0]*step;
        for (let at=origin;at<limit;at+=step)
            if (at>=first) events.push({time:start+(at-first)/rate,click:at===origin?1800:1100});
        for (const {items,ch,t} of tracks) {
            let lo=0,hi=items.length;
            while (lo<hi) { const mid=(lo+hi)>>1; if(items[mid].at<first) lo=mid+1; else hi=mid; }
            for (let j=lo;j<items.length && items[j].at<limit;j++) {
                const {at,n,off,cc,value} = items[j], time = start+(at-first)/rate;
                if (!n) { events.push({time,ch,cc,value}); continue; }
                const pitch = soundingPitch(t,n);
                let length = (Math.min(off,end)-at)/rate, velocity = n.velocity;
                if (/Staccato|Palm mute|Dead note/.test(n.technique)) length *= .4;
                if (/Ghost note|Hammer-on|Pull-off/.test(n.technique)) velocity *= .65;
                if (/Accent|accent|Slap|Pop/.test(n.technique)) velocity *= 1.25;
                const count = n.technique.includes("Tremolo picking") ? Math.max(1,Math.round(length*10)) : 1;
                for (let k=0;k<count;k++) {
                    events.push({time:time+k*length/count,ch,pitch,velocity:Math.min(127,Math.round(velocity))});
                    events.push({time:time+(k+1)*length/count,ch,pitch});
                }
                if (/Bend|Slide|Vibrato/.test(n.technique)) {
                    const vibrato = n.technique.includes("Vibrato");
                    for(let k=0;k<16;k++) events.push({time:time+k*length/16,ch,cc:-1,
                        value:vibrato?Math.round(700*Math.sin(k*Math.PI/2)):Math.min(8100,k*1050)});
                    events.push({time:time+length,ch,cc:-1,value:0});
                }
            }
        }
        if (limit===end) break;
    }
    const sourceSpan = edit("timeline").spans.find(([a,b])=>a<=from && b>from);
    const offset = sourceSpan ? sourceSpan[3]/1000+(from-sourceSpan[0])/(sourceSpan[2]*8) : 0;
    return {events:events.sort((a,b)=>a.time-b.time),bars,duration,offset};
}
async function play(fromCursor=false) {
    if (playback) return stop();
    const token = ++generation;
    element("play").textContent = "Loading…";
    try {
        const player = await samples();
        if (generation!==token) return;
        const score = project(), {events,bars,duration,offset} = schedule(score,fromCursor);
        const original = recording && element("original").checked;
        if (original && offset>=recording.duration) throw Error("The cursor is beyond the recording.");
        if (!duration) throw Error("No playable bars in this range.");
        const clickBus = audio.createGain();
        clickBus.connect(audio.destination);
        clickBus.gain.value = pressed("metronome") ? .8 : 0;
        const last = channel(score.tracks.length-1);
        for (let i=player.midiChannels.length;i<=last;i++) player.addNewChannel();
        for (let i=0;i<100 && player.midiChannels.length<=last;i++) await new Promise(resolve=>setTimeout(resolve,10));
        if (generation!==token) return;
        score.tracks.forEach((t,i)=>{
            const ch = channel(i);
            player.midiChannels[ch].setDrums(t.drums);
            player.programChange(ch,t.drums?0:t.program);
            player.pitchWheel(ch,8192);
            player.controllerChange(ch,64,0);
        });
        let start = audio.currentTime+.06,index = 0;
        let source;
        if (original) {
            source = audio.createBufferSource();
            source.buffer = recording;
            source.playbackRate.value = +element("speed").value/100;
            source.connect(audio.destination);
            source.loop = pressed("loop");
            source.loopStart = offset;
            source.loopEnd = Math.min(recording.duration,offset+duration*source.playbackRate.value);
            source.start(start,offset);
        }
        const update = ()=>{
            let elapsed = audio.currentTime-start;
            if (elapsed>=duration) {
                if (!pressed("loop")) return stop();
                player.stopAll(true);
                index = 0;
                start += duration;
                elapsed -= duration;
            }
            while (index<events.length && events[index].time<elapsed+.06) {
                const e = events[index++], when = start+e.time;
                const opts = {time:when};
                if (e.click) {
                    const osc = audio.createOscillator(), gain = audio.createGain();
                    osc.frequency.value = e.click;
                    gain.gain.setValueAtTime(.18,when);
                    gain.gain.exponentialRampToValueAtTime(.001,when+.055);
                    osc.connect(gain).connect(clickBus);
                    osc.start(when); osc.stop(when+.06);
                } else if (original) continue;
                else if (e.cc===-1) player.pitchWheel(e.ch,e.value+8192,opts);
                else if (e.cc!==undefined) player.controllerChange(e.ch,e.cc,e.value,opts);
                else if (e.velocity) player.noteOn(e.ch,e.pitch,e.velocity,opts);
                else player.noteOff(e.ch,e.pitch,opts);
            }
            const bar = bars.findLast(b=>b.start<=elapsed);
            if (bar) command(5,Math.floor(bar.first+(elapsed-bar.start)*bar.rate));
        };
        playback = {tracks:score.tracks,source,clickBus,timer:setInterval(update,20)};
        levels();
        element("play").textContent = "■ Stop";
        update();
    } catch (error) { stop(); reportMessage("Playback failed. "+error.message); console.error(error); }
    finally { if(!playback) element("play").textContent = "▶ Play"; }
}
element("speed").oninput = e=>element("speedValue").value = e.target.value+"%";
element("speed").onchange = element("written").onchange = ()=>{ if(playback){stop();play();} };
element("loop").onclick = ()=>{
    element("loop").setAttribute("aria-pressed",!pressed("loop"));
    if (playback) { stop();play(); }
};