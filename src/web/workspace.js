function edit(op,params={}) {
    window.editRequest = JSON.stringify({op,...params});
    const result = JSON.parse(engine.UTF8ToString(engine._editCommand()));
    if (result.error) throw Error(result.error);
    return result;
}
const state = () => edit("state");
const view = params => edit("view",params);
const current = () => project().tracks[state().part];
const options = values => values.map(x=>Array.isArray(x) ? new Option(x[1],x[0]) : new Option(x,x));
const range = (min,max) => ({min,max});
function form(title,fields,apply,submit="Apply") {
    const dialog = element("dialog"), inputs = element("inputs");
    dialog.querySelector("h2").textContent = title;
    element("problem").textContent = "";
    element("apply").textContent = submit;
    inputs.replaceChildren();
    const controls = fields.map(([key,label,value,spec])=>{
        const row = document.createElement("label");
        row.textContent = label;
        const control = document.createElement(Array.isArray(spec) ? "select" : "input");
        control.name = key;
        if (Array.isArray(spec)) control.append(...options(spec));
        else if (typeof value === "boolean") {
            control.type = "checkbox";
            control.checked = value;
        } else if (typeof value === "number") {
            control.type = "number";
            Object.assign(control,spec);
            control.required = true;
        }
        control.value = value;
        row.append(control);
        inputs.append(row);
        return [key,control,typeof value];
    });
    element("fields").onsubmit = async event=>{
        event.preventDefault();
        const data = Object.fromEntries(controls.map(([key,c,type])=>[key,
            type === "boolean" ? c.checked : type === "number" ? Number(c.value) : c.value]));
        try {
            if (await apply(data) !== false) dialog.close();
        } catch (error) { element("problem").textContent = error.message; }
    };
    element("cancel").onclick = ()=>dialog.close();
    dialog.showModal();
}
const simple = (title,op,fields) => form(title,fields,p=>edit(op,p));
function instrument(add=false) {
    const t = add ? {name:"Guitar",program:24,guitar:true,tuning:[64,59,55,50,45,40],high:24,showTuning:true} : current();
    let custom = [];
    try { custom = JSON.parse(localStorage.getItem("mt-tunings")||"[]"); } catch {}
    const tunings = [...edit("presets").list,...custom];
    form(add?"Add track":"Instrument and tuning",[
        ["name","Track name",t.name],["kind","Instrument type",t.drums?"drums":t.guitar?"guitar":"score",
            [["guitar","Fretted"],["score","Standard notation"],["drums","Drums"]]],
        ["value","MIDI program (0–127)",t.program,range(0,127)],
        ["preset","Tuning preset",-1,[[-1,"Custom"],...tunings.map((x,i)=>[i,x.name])]],
        ["tuning","Open pitches (high to low)",t.tuning.join(", ")],
        ["savePreset","Save as preset (optional)",""],
        ["capo","Capo",t.capo||0,range(0,24)],["partial","Partial capo",t.partialCapo||0,range(0,24)],
        ["strings","Partial capo strings",[...t.tuning.keys()].filter(i=>t.partialMask & (1<<i)).map(i=>i+1).join(", ")],
        ["low","Lowest fret",t.low||0,range(0,36)],["high","Highest fret",t.high,range(0,36)],
        ["bass","Bass clef",!!t.bass],["flats","Prefer flats",!!t.flats],["show","Show tuning",!!t.showTuning],
        ...add?[]:[["keep","Keep fingering when retuning",true]]
    ],p=>{
        const numbers = text => text.trim() ? text.trim().split(/[,\s]+/).map(Number) : [];
        p.tuning = numbers(p.tuning);
        if (!p.tuning.length || p.tuning.some(n=>!Number.isInteger(n)||n<0||n>127)) throw Error("Enter MIDI pitches from 0 to 127.");
        p.mask = numbers(p.strings).reduce((mask,i)=>{
            if (!Number.isInteger(i)||i<1||i>p.tuning.length) throw Error("Check partial capo strings.");
            return mask | 1<<(i-1);
        },0);
        const chosen = tunings[p.preset];
        if (chosen && chosen.pitches.join()===p.tuning.join()) p.label = chosen.name;
        if (p.savePreset.trim()) {
            p.label = p.savePreset.trim();
            if (tunings.some(x=>x.name===p.label)) throw Error("Choose a unique preset name.");
            localStorage.setItem("mt-tunings",JSON.stringify([...custom,{name:p.label,pitches:p.tuning,bass:p.bass}]));
        }
        edit(add?"add":"instrument",p);
    });
    const fields = element("fields").elements;
    fields.preset.onchange = ()=>{
        const preset = tunings[fields.preset.value];
        if (!preset) return;
        fields.tuning.value = preset.pitches.join(", ");
        fields.bass.checked = preset.bass;
        fields.strings.value = "";
    };
}
function properties() {
    const s = project();
    simple("Score properties","properties",[["title","Title",s.title],["value","Tempo (BPM)",s.bars[0][2]||s.bpm,range(1,999)]]);
}
function barSettings() {
    const i = state().bar, b = project().bars[i];
    simple("Bar "+(i+1),"bar",[["value","Beats",b[0],range(1,32)],["unit","Beat unit",b[1],[1,2,4,8,16,32]],
        ["following","Apply meter to following bars",false],["tempo","BPM (0 inherits)",b[2],range(0,999)],["ending","Ending",b[3],[[0,"None"],1,2]],
        ["begin","Start repeat",b[4]],["repeat","End repeat",b[5]]]);
}
function quantise() {
    form("Quantise MIDI",[["selected","Selected notes only",!!state().ids.length],
        ["value","Rhythm",0,[[0,"Automatic"],[480,"Quarter"],[240,"Eighth"],[120,"16th"],[60,"32nd"],[30,"64th"],
        [160,"Eighth triplets"],[80,"16th triplets"],[96,"Quintuplets"],[-1,"Swing to straight eighths"]]],
        ["phase","Beat offset (ticks)",0,range(-240,240)],["overwrite","Include manually edited notes",false]],
        p=>{
            const {changes} = edit("quantise",{...p,preview:true});
            if (!changes) throw Error("No changes with these settings.");
            if (!confirm("Apply changes to "+changes+" notes?")) return false;
            edit("quantise",p);
        },"Preview");
}
function alternatives() {
    const {labels} = edit("choices",{value:5});
    form("Alternative fingerings",[["index","String : fret",0,labels.map((s,i)=>[i,s])]],p=>edit("choices",{value:5,...p}));
}
function merge() {
    const tracks = project().tracks;
    const sources = tracks.flatMap((t,i)=>t.drums||!t.notes.length ? [] : [["track"+i,(i+1)+" · "+t.name+" ("+t.notes.length+")",true]]);
    if (sources.length<2) throw Error("Choose a project with at least two non-empty pitched tracks.");
    const tunings = [[-1,"Standard guitar"],...tracks.flatMap((t,i)=>t.guitar&&!t.bass ? [[i,t.name]] : [])];
    form("Merge into a new guitar track",[...sources,["value","Tuning",-1,tunings],["span","Maximum fret span",5,range(1,12)],
        ["mute","Mute original tracks",true]],p=>{
        const summary = edit("merge",{...p,preview:true});
        if (!confirm(summary.input+" notes · "+summary.combined+" combined · "+summary.shifted+" octave shifts · "+
            summary.removed+" removed. Create a new guitar part with "+summary.output+" notes?")) return false;
        edit("merge",p);
    },"Preview");
}
const key = (value,mods=0)=>edit("key",{value,mods});
const ins = 0x01000006, del = ins+1, ctrl = 0x04000000, shift = 0x02000000;
function selected(fn) {
    return ()=>{
        if (!state().ids.length) throw Error("Select notes first.");
        return fn();
    };
}
const flags = {page:true,neck:false,light:false,locks:false,ties:false};
const toggle = name => ()=>view({[name]:flags[name]=!flags[name]});
const click = id=>()=>element(id).click();
const menuItems = {
    File:[
        ["New project",()=>replace(JSON.stringify({mt:1,title:"Untitled",bpm:120,bars:[[4,4,0,0,false,false]],tracks:[{name:"Guitar",notes:[]}]})),"Ctrl+Alt+N"],
        ["Open…",()=>openFile(".mt,.mid,.midi,.gp,.gp3,.gp4,.gp5,.gpx,.musicxml,.xml,.mxl"),"Ctrl+O"],
        ["Recent projects and recovery…",openRecent],["Guitar study",()=>replace("",-1)],
        ["Save",()=>save(),"Ctrl+S"],["Save as…",()=>save(true),"Ctrl+Shift+S"],
        ["Download project",()=>save(false,true)],["Import MIDI…",()=>openFile(".mid,.midi"),"Ctrl+I"],["Attach original audio…",click("audioFile")],
        ["Export MIDI",()=>download(toMidi(project()),".mid"),"Ctrl+E"],
        ["Export MusicXML",()=>download(musicXml(project()),".musicxml")],
        ["Export Guitar Pro…",()=>form("Export Guitar Pro",[["version","File version",5,[[5,"Guitar Pro 5"],[4,"Guitar Pro 4"],[3,"Guitar Pro 3"],[7,"Guitar Pro 7"]]]],async ({version})=>{
            if (version===7) return exportGp();
            download(legacyGp(project(),version),".gp"+version);
            reportMessage("Exported GP"+version+". Check tempo changes and effects. Keep an .mt copy.");
        },"Export")],["Score properties…",properties]
    ],
    Edit:[
        ["Undo",click("undo"),"Ctrl+Z"],["Redo",click("redo"),"Ctrl+Y"],
        ["Cut",selected(()=>edit("cut")),"Ctrl+X"],["Copy",selected(()=>edit("copy")),"Ctrl+C"],
        ["Paste",()=>edit("paste"),"Ctrl+V"],["Select all notes",()=>edit("all"),"Ctrl+A"],
        ["Delete notes",click("delete"),"Backspace"],["Insert rest",()=>edit("rest"),"R"],
        ["Move up one string",()=>edit("move",{value:-1}),"Alt+Up"],["Move down one string",()=>edit("move",{value:1}),"Alt+Down"],
        ["Lock / unlock fingering",selected(()=>edit("lock")),"Ctrl+Shift+L"],
        ["Regenerate TAB…",()=>simple("Regenerate TAB","tab",[["value","Maximum fret span",5,range(1,12)]])],
        ["Alternative fingerings…",alternatives],["Quantise…",quantise],["Quantise to grid",selected(()=>edit("snap")),"Q"],
        ["Performance timing…",selected(()=>simple("Performance timing","timing",[["value","Offset (ticks)",0,range(-1920,1920)],["gate","Length adjustment",0,range(-1920,1920)]]))],
        ["Reset performance timing",selected(()=>edit("reset"))],
        ["Humanise…",selected(()=>simple("Humanise","human",[["value","Maximum shift (ticks)",15,range(0,240)]]))],
        ["Velocity…",selected(()=>form("Velocity",[["value","MIDI velocity",96,range(1,127)]],p=>command(8,p.value)))]
    ],
    Bar:[
        ["Bar settings…",barSettings,"Ctrl+T"],["Go to bar…",()=>simple("Go to bar","goto",[["value","Bar",state().bar+1,range(1,project().bars.length)]]),"Ctrl+G"],["Append bar",click("bar")],
        ["Insert bar",()=>key(ins),"Insert"],["Remove bar",()=>key(del,ctrl),"Ctrl+Delete"],
        ["Insert beat",()=>key(ins,ctrl),"Ctrl+Insert"],["Remove beat",()=>key(del,shift),"Shift+Delete"],
        ["Copy bars",()=>key(67,ctrl|shift),"Ctrl+Shift+C"],["Cut bars",()=>key(88,ctrl|shift),"Ctrl+Shift+X"],
        ["Chord symbol…",()=>simple("Chord symbol","chord",[["name","At cursor",project().chords.find(([at])=>at===state().tick)?.[1]||""]])]
    ],
    Track:[
        ["Add track…",()=>instrument(true),"Ctrl+Shift+Insert"],["Merge tracks…",merge],
        ["Instrument and tuning…",()=>instrument()],["Mute / unmute",click("mute")],
        ["Remove track",()=>{if(project().tracks.length===1) throw Error("Keep at least one track.");
            if(confirm("Remove "+current().name+" and its notes?")) edit("remove");}]
    ],
    View:[
        ["Score + TAB",()=>{switchView(0);view({mode:true,value:0});}],
        ["Standard notation",()=>{switchView(0);view({mode:true,value:1});}],
        ["Tablature",()=>{switchView(0);view({mode:true,value:2});}],
        ["Piano roll below score",click("staff")],["Piano roll only",click("roll")],["Detached piano roll",()=>{switchView(0);view({floating:true});}],
        ["Fretboard",toggle("neck"),"Ctrl+F6"],["Page / continuous",toggle("page"),"Ctrl+Shift+P"],
        ["Light / dark score",toggle("light")],["Show TAB locks",toggle("locks")],["Show TAB ties",toggle("ties")],
        ["Spacing and zoom…",()=>form("Spacing and zoom",[
            ["size","Staff size (%)",layout.size,range(45,180)],["measures","Bars per system",layout.measures,range(1,32)],
            ["spacing","TAB spacing",layout.spacing,range(10,36)],["zoom","Piano roll zoom",layout.zoom,range(30,400)],
            ["labels","Piano roll labels",layout.labels,[[0,"String number"],[1,"String name"],[2,"Both"]]]
        ],p=>{Object.assign(layout,p);view(p);})],
        ["Editing tools",click("toolsToggle"),"F2"],["Mixer",click("studioToggle")],
        ["Full screen",()=>document.fullscreenElement?document.exitFullscreen():document.documentElement.requestFullscreen()]
    ],
    Playback:[["Play / stop",click("play"),"Space"],["Play from cursor",()=>play(true)],["Play from beginning",()=>{stop();play();},"Ctrl+Space"],["Stop",stop,"Escape"],["Loop",click("loop"),"F9"],
        ["Metronome",click("metronome")],["Tempo…",properties],["Written timing",click("written")],["Original audio",()=>element("original").disabled?element("audioFile").click():element("original").click()]]
};
const layout = {size:90,measures:12,spacing:15,zoom:100,labels:0};
const shortcuts = new Map();
function closeMenus() {
    document.querySelectorAll(".popup").forEach(node=>node.hidden=true);
    document.querySelectorAll("#menus [aria-expanded]").forEach(b=>b.setAttribute("aria-expanded",false));
}
for (const [name,items] of Object.entries(menuItems)) {
    const head = document.createElement("button"), popup = document.createElement("div");
    head.textContent = name;
    head.setAttribute("aria-expanded",false);
    popup.className = "popup";
    popup.hidden = true;
    element("menus").append(head,popup);
    head.onclick = ()=>{
        const open = popup.hidden;
        closeMenus();
        popup.hidden = !open;
        head.setAttribute("aria-expanded",open);
        popup.style.left = Math.max(0,Math.min(head.getBoundingClientRect().left,innerWidth-popup.offsetWidth))+"px";
        popup.style.top = head.getBoundingClientRect().bottom+"px";
    };
    for (const [label,action,shortcut] of items) {
        const item = document.createElement("button");
        item.textContent = label;
        item.onclick = async ()=>{
            closeMenus();
            try { await action(); } catch (error) { reportMessage(error.message); }
        };
        if (shortcut) {
            const hint = document.createElement("kbd");
            hint.textContent = shortcut;
            item.append(hint);
            shortcuts.set(shortcut.toLowerCase(),item.onclick);
        }
        popup.append(item);
    }
}
document.addEventListener("pointerdown",ev=>{if(!ev.target.closest("#menus")) closeMenus();},true);
document.addEventListener("keydown",ev=>{
    if (!engine || element("dialog").open || ev.target.matches("input,textarea,select")) return;
    if (ev.key==="Escape") closeMenus();
    const key = (ev.ctrlKey||ev.metaKey?"ctrl+":"")+(ev.altKey?"alt+":"")+(ev.shiftKey?"shift+":"")+
        (ev.key===" "?"space":ev.key.toLowerCase().replace(/^arrow/,""));
    const action = shortcuts.get(key==="ctrl+shift+z"?"ctrl+y":key);
    if (action) { ev.preventDefault(); ev.stopImmediatePropagation(); action(); }
},true);
element("voice").append(...options([1,2,3,4].map(n=>[n,"Voice "+n])));
element("tuplet").append(...options([[0,"Straight"],...[3,5,6,7,9,10,11,12,13].map(n=>[n,n+"-tuplet"])]));
for (const id of ["voice","tuplet"]) element(id).onchange = e=>edit(id,{value:+e.target.value});
element("lane").append(...options([[-3,"Hidden"],[-2,"Velocity"],[-1,"Pitch bend"],...Array.from({length:128},(_,n)=>[n,"CC "+n])]));
element("lane").onchange = e=>view({lane:+e.target.value});
element("free").onchange = e=>view({free:e.target.checked});
element("rest").onclick = ()=>edit("rest");
let baseTicks = 480, dots = 0;
function duration(ticks=baseTicks,count=dots) {
    baseTicks = ticks;
    dots = count;
    element("dot").setAttribute("aria-pressed",!!dots);
    element("dot").textContent = dots===2 ? "Double dot" : "Dotted";
    command(4,Math.floor(ticks*[1,1.5,1.75][dots]));
}
element("dot").onclick = ()=>duration(baseTicks,dots===1?0:1);
shortcuts.set(".",click("dot"));
shortcuts.set("ctrl+.",()=>duration(baseTicks,dots===2?0:2));
shortcuts.set("shift+?",()=>{
    element("tuplet").value = element("tuplet").value==="3"?0:3;
    element("tuplet").dispatchEvent(new Event("change"));
});
for (const k of ["=","shift++","-","shift+_"])
    shortcuts.set(k,()=>duration(Math.max(30,Math.min(1920,baseTicks*(k==="-"||k==="shift+_"?2:.5)))));
for (const [key,step] of [["ctrl+up",-1],["ctrl+down",1]])
    shortcuts.set(key,()=>{command(3,state().part+step);refreshMixer();});
shortcuts.set("ctrl+shift+delete",click("delete"));
const effectKeys = ["h","","s","shift+b","v","shift+!","p","","i","x","o",";","shift+:","n","shift+)","shift+$","","y","ctrl+alt+y","ctrl+alt+v","","g","shift+<"];
effectKeys.forEach((key,i)=>{
    if (!key) return;
    const button = element("effects").children[i];
    button.title += " ("+key.toUpperCase()+")";
    shortcuts.set(key,()=>{
        if (key!=="h") return button.click();
        window.selectedTechnique = "Hammer-on";
        command(7,2);
    });
});
element("addTrack").onclick = ()=>instrument(true);
element("instrument").onclick = ()=>instrument();
element("tempo").onclick = properties;
init();