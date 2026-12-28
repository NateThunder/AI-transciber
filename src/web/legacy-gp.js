// GP3, GP4 and GP5.00 store one rhythmic stream per voice. Split at every
// attack and release, tying sustained strings across each split and barline.
function legacyGp(score,version) {
    const five = version===5, four = version>=4;
    const bytes = [], byte = (...values)=>bytes.push(...values);
    const int = n=>byte(n,n>>8,n>>16,n>>24);
    const fill = (length,n=0)=>byte(...Array(length).fill(n));
    function text(value,width) {
        const chars = Array.from(value.slice(0,width||255),c=>c.charCodeAt(0)>255?63:c.charCodeAt(0));
        if (!width) int(chars.length+1);
        byte(chars.length,...chars);
        if (width) fill(width-chars.length);
    }
    if (score.tracks.length>15) throw Error("Legacy GP export supports up to 15 tracks here.");
    text("FICHIER GUITAR PRO v"+version+".00",30);
    text(score.title);
    for(let i=0;i<(five?8:7);++i) text("");
    int(0);
    if (!five) byte(0);
    if (four) { int(0); for(let i=0;i<5;i++){int(1);int(0);} }
    if (five) {
        [210,297,10,10,15,15,100].forEach(int);
        byte(1,1);
        text("%title%");
        for(let i=0;i<10;i++) text("");
    }
    int(score.bars[0][2]||score.bpm);
    int(0);
    if (four) byte(0);
    for(let i=0;i<64;i++) {
        int(i===9?-1:score.tracks[i>9?i-1:i]?.program||0);
        byte(13,8,0,0,0,0,0,0);
    }
    if (five) { fill(38,255);int(0); }
    int(score.bars.length);
    int(score.tracks.length);
    score.bars.forEach(([beats,unit,tempo,ending,begin,repeat],i)=>{
        if (i && five) byte(0);
        byte(3|(begin?4:0)|(repeat?8:0)|(ending?16:0),beats,unit);
        if (repeat) byte(five?2:1);
        if (ending) byte(ending);
        if (five) { byte(2,2,2,2);if(!ending)byte(0);byte(0); }
    });
    score.tracks.forEach((t,i)=>{
        if (!t.guitar || t.tuning.length>7 || t.notes.some(n=>n.string<0 || n.voice>(five?2:1)))
            throw Error("GP"+version+" needs playable TAB on up to seven strings and "+(five?"two voices.":"one voice."));
        if (five) byte(0);
        byte(five?8|(t.mute?32:0):0);
        text(t.name,40);
        int(t.tuning.length);
        for (let k=0;k<7;k++) int((t.tuning[k]||0)+((t.partialMask&(1<<k))?Math.max(0,t.partialCapo-t.capo):0));
        const ch = i+(i>=9?2:1);
        [1,ch,ch,t.high,t.capo].forEach(int);
        byte(60,125,190,0);
        if (five) {
            byte(3,0,0,0,0);
            int(0); int(0); int(100); fill(12);
            int(-1); int(0); int(-1); byte(255,255,0);
        }
    });
    if (five) fill(2);
    const durations = [];
    for (let power=0;power<=6;power++) {
        const length = 1920>>power;
        durations.push([length,power-2,0],[length*1.5,power-2,1],[length*2/3,power-2,32,3],[length*4/5,power-2,32,5]);
    }
    durations.sort((a,b)=>b[0]-a[0]);
    function writeNote(n,t,at) {
        const tied = n.tick<at, fx = name=>!tied && n.technique.split("|").includes(name);
        const a = (fx("Hammer-on")||fx("Pull-off")?2:0)|(fx("Let ring")?8:0)|(!four&&fx("Slide")?4:0);
        const artificial = fx("Artificial harmonic");
        const b = four ? (fx("Staccato")?1:0)|(fx("Palm mute")?2:0)|(fx("Slide")?8:0)|
            (artificial||fx("Natural harmonic")||fx("Harmonic")?16:0)|(fx("Vibrato")?64:0) : 0;
        const flags = 48|(a||b?8:0)|(fx("Ghost note")?4:0)|(fx("Accent")?64:0)|(five&&fx("Heavy accent")?2:0);
        const fret = n.harmonic ? n.harmonic.kind==="natural"?n.harmonic.touchFret:n.harmonic.baseFret :
            n.pitch-t.tuning[n.string]-Math.max(t.capo,t.partialMask&(1<<n.string)?t.partialCapo:0);
        byte(flags,tied?2:fx("Dead note")?3:1,Math.max(1,Math.min(8,Math.round(n.velocity/16))),tied?0:fret);
        if (five) byte(0);
        if (a||b) {
            byte(a);
            if (four) byte(b);
            if (b&8) byte(1);
            if (b&16) {
                byte(artificial?(five?2:15):1);
                if (artificial && five) byte(n.pitch%12,0,1);
            }
        }
    }
    let start = 0;
    for (const [beats,unit] of score.bars) {
        const end = start+beats*1920/unit;
        for (const t of score.tracks) {
            for (let voice=1;voice<=(five?2:1);voice++) {
                const notes = t.notes.filter(n=>n.voice===voice && n.tick<end && n.tick+n.length>start);
                if (!notes.length && voice===2) {int(0);continue;}
                const edges = [...new Set([start,end,...notes.flatMap(n=>[Math.max(n.tick,start),Math.min(n.tick+n.length,end)])])].sort((a,b)=>a-b);
                const countAt = bytes.length;
                int(0);
                let count = 0;
                for (let i=1;i<edges.length;i++) {
                    let at = edges[i-1];
                    const group = notes.filter(n=>n.tick<=at && n.tick+n.length>at).sort((a,b)=>a.string-b.string);
                    if (new Set(group.map(n=>n.string)).size!==group.length) throw Error("Resolve overlapping notes on the same string before GP export.");
                    const mask = group.reduce((m,n)=>m|(64>>n.string),0);
                    while (at<edges[i]) {
                        const d = durations.find(([ticks])=>ticks<=edges[i]-at && ((edges[i]-at-ticks)===0 || (edges[i]-at-ticks)>=20));
                        if (!d) throw Error("Quantise to a supported GP rhythm first.");
                        byte(d[2]|(mask?0:64));
                        if (!mask) byte(2);
                        byte(d[1]);
                        if (d[3]) int(d[3]);
                        byte(mask);
                        for (const n of group) writeNote(n,t,at);
                        if (five) byte(0,0);
                        count++; at+=d[0];
                    }
                }
                for(let k=0;k<4;k++) bytes[countAt+k] = count>>(8*k);
            }
            if (five) byte(0);
        }
        start = end;
    }
    if (!four) int(0);
    return Uint8Array.from(bytes);
}