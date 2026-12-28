// alphaTab reads GP3–GP7 and MusicXML entirely in the browser.
const notation = () => import("./alphaTab.core.min.mjs");
async function importNotation(bytes) {
    const {importer,model} = await notation();
    const score = importer.ScoreLoader.loadScoreFromBytes(bytes);
    let nextId = 1;
    const bars = score.masterBars.map(b=>[b.timeSignatureNumerator,b.timeSignatureDenominator,
        Math.round(b.tempoAutomations[0]?.value||0),b.alternateEndings&3 || 0,b.isRepeatStart,b.isRepeatEnd]);
    for (const b of bars) if (b[3]===3) b[3]=0;
    const tracks = score.tracks.flatMap(track=>track.staves.map(staff=>{
        const guitar = staff.tuning.length>0 && !staff.isPercussion;
        const tuning = guitar ? staff.tuning : [64,59,55,50,45,40];
        const notes = [];
        for (const bar of staff.bars) for (const voice of bar.voices) for (const beat of voice.beats) {
            for (const note of beat.notes) {
                const string = guitar && note.isStringed ? tuning.length-note.string : -1;
                const effects = [];
                for (const [test,label] of [[note.isLetRing,"Let ring"],[note.isPalmMute,"Palm mute"],
                    [note.isGhost,"Ghost note"],[note.isDead,"Dead note"],[note.isStaccato,"Staccato"],
                    [note.vibrato,"Vibrato"],[note.slideOutType,"Slide"],[note.hasBend,"Bend"],
                    [note.isHammerPullOrigin,note.hammerPullDestination?.fret<note.fret?"Pull-off":"Hammer-on"]])
                    if (test) effects.push(label);
                const pitch = note.realValue;
                let harmonic;
                if (note.isHarmonic && string>=0) {
                    const natural = note.harmonicType===model.HarmonicType.Natural;
                    const touchFret = natural ? note.fret : note.fret+12;
                    const interval = natural ? {12:12,7:19,19:19,5:24,24:24,4:28,9:28,16:28,3:31}[touchFret] : touchFret;
                    if (pitch===tuning[string]+staff.capo+interval) {
                        harmonic = {kind:natural?"natural":"artificialOctave",baseFret:natural?0:note.fret,touchFret};
                        effects.push(natural?"Natural harmonic":"Artificial harmonic");
                    }
                }
                const fret = pitch-tuning[string]-staff.capo;
                const assigned = harmonic || (fret>=0 && fret<=36) ? string : -1;
                notes.push({id:nextId++,tick:Math.round(beat.absoluteDisplayStart/2),
                    length:Math.max(1,Math.round(beat.displayDuration/2)),voice:Math.min(4,voice.index+1),
                    pitch,string:assigned,locked:assigned>=0,tie:note.isTieOrigin,
                    velocity:Math.min(127,16*(1+beat.dynamics)),technique:effects.join("|"),harmonic});
            }
        }
        return {name:track.name||"Track",guitar,tuning,notes,drums:staff.isPercussion,
            high:Math.min(36,127-Math.max(...tuning)-staff.capo),capo:staff.capo,program:track.playbackInfo.program};
    }));
    if (!tracks.length || !bars.length || nextId>30001 || bars.length>10000) throw Error("Unsupported score size.");
    return {mt:1,title:score.title||"Untitled",bpm:Math.round(score.tempo)||120,bars,tracks,nextId,sourceTab:tracks.some(t=>t.notes.some(n=>n.string>=0))};
}
function writtenType(length) {
    const names = ["whole","half","quarter","eighth","16th","32nd","64th"];
    for (const [i,name] of names.entries()) {
        const base = 1920>>i;
        if (length===base || length===base*1.5)
            return "<type>"+name+"</type>"+(length===base?"":"<dot/>");
        if (length===base*2/3)
            return "<type>"+name+"</type><time-modification><actual-notes>3</actual-notes><normal-notes>2</normal-notes></time-modification>";
    }
    return "";
}
function musicXml(score) {
    const escape = text=>text.replaceAll("&","&amp;").replaceAll("<","&lt;").replaceAll(">","&gt;");
    const spelling = (pitch,prefix="")=>{
        const step = "CCDDEFFGGAAB"[pitch%12], sharp = [1,3,6,8,10].includes(pitch%12);
        return "<"+prefix+"step>"+step+"</"+prefix+"step>"+(sharp?"<"+prefix+"alter>1</"+prefix+"alter>":"")+
            "<"+prefix+"octave>"+(Math.floor(pitch/12)-1)+"</"+prefix+"octave>";
    };
    let xml = '<?xml version="1.0" encoding="UTF-8"?><score-partwise version="4.0"><work><work-title>'+escape(score.title)+'</work-title></work><part-list>';
    score.tracks.forEach((t,i)=>{
        const id = "P"+(i+1);
        xml += '<score-part id="'+id+'"><part-name>'+escape(t.name)+'</part-name><score-instrument id="'+id+'-I1"><instrument-name>'+
            escape(t.name)+'</instrument-name></score-instrument><midi-instrument id="'+id+'-I1"><midi-channel>'+
            (t.drums?10:1+i%9)+'</midi-channel><midi-program>'+(t.program+1)+'</midi-program></midi-instrument></score-part>';
    });
    xml += "</part-list>";
    score.tracks.forEach((t,i)=>{
        xml += '<part id="P'+(i+1)+'">';
        let at = 0;
        const notes = [...t.notes].sort((a,b)=>a.tick-b.tick || a.voice-b.voice);
        let cursor = 0, active = [];
        score.bars.forEach(([beats,unit,tempo,ending,begin,repeat],j)=>{
            const end = at+beats*1920/unit;
            active = active.filter(n=>n.tick+n.length>at);
            while (cursor<notes.length && notes[cursor].tick<end) active.push(notes[cursor++]);
            xml += '<measure number="'+(j+1)+'"><attributes><divisions>480</divisions><time><beats>'+beats+'</beats><beat-type>'+unit+'</beat-type></time>';
            if (!j && t.guitar) {
                xml += "<clef><sign>TAB</sign><line>5</line></clef><staff-details><staff-lines>"+t.tuning.length+"</staff-lines>";
                t.tuning.map((p,k)=>p+((t.partialMask&(1<<k))?Math.max(0,t.partialCapo-t.capo):0)).reverse().forEach((p,k)=>xml+='<staff-tuning line="'+(k+1)+'">'+spelling(p,"tuning-")+'</staff-tuning>');
                xml += "<capo>"+t.capo+"</capo></staff-details>";
            }
            xml += "</attributes>";
            if (begin||ending) xml += '<barline location="left">'+(ending?'<ending number="'+ending+'" type="start"/>':'')+(begin?'<repeat direction="forward"/>':'')+'</barline>';
            if (tempo||!j) xml += '<direction><direction-type><words>♩ = '+(tempo||score.bpm)+'</words></direction-type><sound tempo="'+(tempo||score.bpm)+'"/></direction>';
            // Each voice advances by complete chord slices. MusicXML readers
            // commonly give every member of a chord its first note's duration.
            const voices = [...new Set(active.map(n=>n.voice))].sort();
            if (!voices.length) voices.push(1);
            for (const voice of voices) {
                if (voice!==voices[0]) xml += "<backup><duration>"+(end-at)+"</duration></backup>";
                const part = active.filter(n=>n.voice===voice);
                const edges = [...new Set([at,end,...part.flatMap(n=>[Math.max(at,n.tick),Math.min(end,n.tick+n.length)])])].sort((a,b)=>a-b);
                for (let k=1;k<edges.length;k++) {
                    const gap = edges[k]-edges[k-1];
                    if (!writtenType(gap) && gap%30===0 && gap>30) {
                        const slice = [1920,960,480,240,120,60,30].find(n=>n<gap);
                        edges.splice(k,0,edges[k-1]+slice);
                    }
                    const start = edges[k-1], stop = edges[k];
                    const group = part.filter(n=>n.tick<=start && n.tick+n.length>start);
                    if (!group.length) xml += "<note><rest/><duration>"+(stop-start)+"</duration><voice>"+voice+"</voice>"+writtenType(stop-start)+"</note>";
                    group.forEach((n,index)=>{
                        const head = n.tick===start, tail = n.tick+n.length===stop;
                        xml += "<note>"+(index?"<chord/>":"")+"<pitch>"+spelling(soundingPitch(t,n))+"</pitch><duration>"+(stop-start)+"</duration>"+
                            (head?"":'<tie type="stop"/>')+(tail?"":'<tie type="start"/>')+"<voice>"+voice+"</voice>"+writtenType(stop-start);
                        xml += "<notations>"+(head?"":'<tied type="stop"/>')+(tail?"":'<tied type="start"/>');
                        if (t.guitar && n.string>=0) {
                            const fret = n.harmonic ? (n.harmonic.kind==="natural"?n.harmonic.touchFret:n.harmonic.baseFret) :
                                n.pitch-t.tuning[n.string]-Math.max(t.capo,(t.partialMask&(1<<n.string))?t.partialCapo:0);
                            xml += "<technical><string>"+(n.string+1)+"</string><fret>"+fret+"</fret>";
                            if (n.harmonic) xml += "<harmonic><"+(n.harmonic.kind==="natural"?"natural":"artificial")+"/><sounding-pitch/></harmonic>";
                            xml += "</technical>";
                        }
                        if (head && n.technique.includes("Staccato")) xml += "<articulations><staccato/></articulations>";
                        xml += "</notations></note>";
                    });
                }
            }
            if (repeat||ending) xml += '<barline location="right">'+(ending?'<ending number="'+ending+'" type="stop"/>':'')+(repeat?'<repeat direction="backward"/>':'')+'</barline>';
            xml += "</measure>";
            at = end;
        });
        xml += "</part>";
    });
    return xml+"</score-partwise>";
}
async function guitarPro(score) {
    const {importer,exporter} = await notation();
    const converted = importer.ScoreLoader.loadScoreFromBytes(new TextEncoder().encode(musicXml(score)));
    return new exporter.Gp7Exporter().export(converted);
}
async function exportGp() {
    download(await guitarPro(project()),".gp");
    reportMessage("Exported Guitar Pro 7. Check rhythms and effects before sharing. Keep an .mt copy.");
}