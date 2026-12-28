"""Run against the packaged site with Playwright, Edge and PyGuitarPro installed."""
import io
import json
import sys
from pathlib import Path

import guitarpro
from playwright.sync_api import sync_playwright


def check(page, url):
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("dialog", lambda d: d.accept())
    page.set_default_timeout(15000)
    page.goto(url)
    page.wait_for_selector("body:not(.busy)")
    js = page.evaluate
    press = page.keyboard.press
    original = js("project()")
    notes = original["tracks"][0]["notes"]
    assert len(notes) == 24
    assert js("edit('presets').list.length") >= 14
    press("Control+a")
    assert js("state().ids.length") == len(notes)
    press("Control+c")
    press("Backspace")
    assert not js("current().notes.length")
    press("Control+v")
    assert js("current().notes.length") == len(notes)
    press("Control+z")
    press("Control+z")
    assert js("project()") == original
    press("Control+y")
    assert not js("current().notes.length")
    press("Control+z")
    press("Control+a")
    page.click('[aria-label="Let ring"]')
    page.click('[aria-label="Vibrato"]')
    assert js('current().notes.every(n=>n.technique==="Let ring|Vibrato")')
    press("Control+z")
    press("Control+z")
    press("Insert")
    assert js("project().bars.length") == 5
    press("Control+z")
    print("Clipboard, undo/redo, selection, effects and bars passed")
    page.click("#addTrack")
    page.fill('[name="name"]', "Test part")
    page.select_option('[name="preset"]',label="Drop D")
    page.click("#apply")
    assert js("current().name==='Test part' && current().tuning.at(-1)===38")
    page.click("#mixer .active .pair button:last-child")
    assert js("mix[1].solo")
    page.click("#undo")
    assert js("project().tracks.length") == 1
    page.select_option("#lane","-2")
    page.select_option("#lane","-3")
    press("Control+F6")
    press("Control+F6")
    js("view({floating:true})")
    page.wait_for_timeout(200)
    assert js("current().notes.length") == 24
    js("switchView(0)")
    assert js("state().part") == 0
    result = js("""()=>{
        const s=project(), t=structuredClone(s.tracks[0]);
        t.notes.forEach(n=>n.id=s.nextId++);
        s.tracks.push(t);
        replace(JSON.stringify(s));
        const params={value:-1,track0:true,track1:true,mute:true,span:5};
        const result=edit("merge",{...params,preview:true});
        if(project().tracks.length!==2) throw Error("Preview mutated the score");
        edit("merge",params);
        return [result.input,result.combined,project().tracks.length,current().name,project().tracks[0].mute];
    }""")
    assert result == [48,24,3,"Merged guitar",True],result
    press("Control+z")
    assert js("project().tracks.length") == 2
    js("replace('',-1)")
    page.click("#tempo")
    page.fill('[name="title"]',"Browser check")
    page.fill('[name="value"]',"103")
    page.click("#apply")
    page.wait_for_function("document.querySelector('#saved').textContent==='Autosaved locally'")
    page.reload()
    page.wait_for_function("document.querySelector('#title').textContent==='Browser check'")
    assert js("project().bpm") == 103
    print("Tracks, tuning, mixer, views and reload recovery passed")
    with page.expect_download() as event:
        page.get_by_role("button",name="File",exact=True).click()
        page.get_by_text("Download project",exact=True).click()
    saved = Path(event.value.path()).read_bytes()
    assert json.loads(saved) == js("project()")
    page.set_input_files("#file",{"name":"test.mt","mimeType":"application/octet-stream","buffer":saved})
    page.wait_for_function("!dirty")
    assert js("project()") == json.loads(saved)
    for version in [3,4,5]:
        data = bytes(js("v=>Array.from(legacyGp(project(),v))",version))
        score = guitarpro.parse(io.BytesIO(data))
        assert score.tempo == 103 and len(score.tracks[0].measures) == 4
        assert sum(len(b.notes) for m in score.tracks[0].measures for b in m.voices[0].beats) == len(notes)
    comparisons = js("""async()=>{
        const s=project();
        const sig=t=>t.tracks[0].notes.map(n=>[n.pitch,n.tick,n.length]).sort().join(";");
        const files=[3,4,5].map(v=>legacyGp(s,v));
        files.push(await guitarPro(s),new TextEncoder().encode(musicXml(s)));
        const results=[sig(fromMidi(toMidi(s),"Test"))===sig(s)];
        for(const data of files){
            const decoded=await importNotation(data);
            results.push(sig(decoded)===sig(s) && decoded.bpm===s.bpm);
            if (!replace(JSON.stringify(decoded))) throw Error("Import failed");
        }
        return results;
    }""")
    assert all(comparisons), comparisons
    independent = js("""async()=>{
        const s=project(),t=s.tracks[0];
        t.notes=t.notes.slice(0,3);
        t.notes[0].length=1440;
        t.notes[1].length=240;
        Object.assign(t.notes[2],{tick:480,length:480,voice:2});
        const results=[];
        for (const data of [new TextEncoder().encode(musicXml(s)),await guitarPro(s),legacyGp(s,5)]) {
            replace(JSON.stringify(await importNotation(data)));
            results.push(current().notes.map(n=>[n.pitch,n.tick,n.length]).sort());
        }
        replace(JSON.stringify(s));
        return results;
    }""")
    assert all(x==[[55,480,480],[59,0,240],[64,0,1440]] for x in independent),independent
    print("MT, MIDI, GP3/4/5/7, MusicXML and independent releases passed")
    assert js("""async()=>{
        const dir=await navigator.storage.getDirectory();
        handle=await dir.getFileHandle("test.mt",{create:true});
        await save();
        const data=await (await handle.getFile()).text();
        await dir.removeEntry("test.mt");
        handle=undefined;
        return data===engine.UTF8ToString(engine._project());
    }""")
    page.click("#loop")
    page.click("#metronome")
    page.click("#play")
    page.wait_for_function("!!playback && !!synth")
    page.wait_for_timeout(350)
    assert js("audio.state==='running' && playback.clickBus.gain.value>0")
    page.click("#mute")
    assert js("!!playback && current().mute")
    page.click("#mute")
    page.click("#play")
    assert js("!playback")
    for width in (1280,1024,960):
        page.set_viewport_size({"width":width,"height":720})
        assert js("document.body.scrollWidth<=innerWidth && element('screen').clientWidth>480")
    assert not errors, errors
    print("Sampled playback, metronome, loop control and desktop layout passed")


if __name__ == "__main__":
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(channel="msedge",headless=True)
        check(browser.new_page(viewport={"width":1366,"height":768}),
              sys.argv[1] if len(sys.argv)>1 else "http://127.0.0.1:8137/demo/")
        browser.close()
