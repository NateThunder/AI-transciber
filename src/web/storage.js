// Project contents and native file handles never leave the browser.
let handle, projectId, pendingSave, changeNumber = 0, restoring = false;
const database = new Promise((resolve,reject) => {
    const request = indexedDB.open("mt-projects",1);
    request.onupgradeneeded = () => request.result.createObjectStore("projects",{keyPath:"id"});
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
});
database.catch(() => reportMessage("Local recovery unavailable. Download your work regularly."));
async function records(action) {
    const db = await database;
    return new Promise((resolve,reject) => {
        const transaction = db.transaction("projects","readwrite");
        const request = action(transaction.objectStore("projects"));
        transaction.oncomplete = () => resolve(request.result);
        transaction.onabort = () => reject(transaction.error);
    });
}
async function recent() {
    return (await records(store => store.getAll())).sort((a,b)=>b.date-a.date);
}
async function snapshot() {
    clearTimeout(pendingSave);
    const data = {id:projectId,title:element("title").textContent,date:Date.now(),dirty,handle,
                  score:engine.UTF8ToString(engine._project()),mix};
    const revision = changeNumber;
    try {
        await records(store => store.put(data));
        if (revision === changeNumber) element("saved").textContent = dirty ? "Autosaved locally" : "Saved";
    } catch {
        element("saved").textContent = "Autosave unavailable";
        reportMessage("Download your project to keep your edits.");
    }
}
function scheduleSave() {
    changeNumber++;
    element("saved").textContent = "Saving locally…";
    clearTimeout(pendingSave);
    pendingSave = setTimeout(snapshot,400);
}
window.scoreChanged = () => {
    if (!engine || restoring) return;
    dirty = true;
    if (!mixing) stop();
    scheduleSave();
    queueMicrotask(refreshMixer);
};
window.addEventListener("visibilitychange",()=>{ if (document.hidden && dirty) snapshot(); });
window.onbeforeunload = event => { if (dirty) { snapshot(); event.preventDefault(); } };
function showProject(entry) {
    resetRecording();
    projectId = entry?.id || crypto.randomUUID();
    handle = entry?.handle;
    dirty = !!entry?.dirty;
    mix = entry?.mix || [];
    changeNumber++;
    element("saved").textContent = dirty ? "Recovered locally" : "";
    refreshMixer();
    switchView(0);
}
async function recover() {
    try {
        const entry = (await recent()).find(r=>r.dirty);
        if (entry && !dirty && confirm("Recover unsaved edits to “"+entry.title+"” from "+new Date(entry.date).toLocaleString()+"?"))
            replace(entry.score,0,entry);
    } catch { reportMessage("Recovery unavailable. Use File → Open or Download project."); }
}
function replace(data,kind=0,entry) {
    if (dirty && !confirm("Leave this project? Save a file first if you need a permanent copy.")) return false;
    if (dirty) snapshot();
    clearTimeout(pendingSave);
    stop();
    restoring = true;
    window.pendingProject = data;
    try {
        if (!engine._loadProject(kind)) throw Error("Invalid or unsupported project.");
        showProject(entry);
        if (!entry?.id) snapshot();
        return true;
    } finally { restoring = false; delete window.pendingProject; }
}
async function openRecent() {
    const list = await recent();
    if (!list.length) return reportMessage("No projects saved in this browser yet.");
    form("Recent projects",[
        ["index","Project",0,list.map((r,i)=>[i,(r.dirty?"Recovery · ":"")+r.title+" · "+new Date(r.date).toLocaleString()])],
        ["remove","Forget this local copy",false]
    ],async ({index,remove})=>{
        const entry = list[index];
        if (remove) {
            if (confirm("Delete this browser copy? Files on disk will be kept.")) await records(store=>store.delete(entry.id));
        } else replace(entry.score,0,entry);
    },"Continue");
}
function download(data,extension) {
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([data],{type:"application/octet-stream"}));
    link.download = (project().title || "Untitled").replace(/[\\/:*?"<>|]/g,"_") + extension;
    link.click();
    setTimeout(()=>URL.revokeObjectURL(link.href),30000);
    reportMessage("Downloading "+link.download);
}
async function save(as=false,manual=false) {
    const version = changeNumber;
    const data = engine.UTF8ToString(engine._project());
    try {
        if (manual || !window.showSaveFilePicker) download(data,".mt");
        else {
            const target = !as && handle || await showSaveFilePicker({
                suggestedName:project().title+".mt",types:[{description:"MT project",accept:{"application/octet-stream":[".mt"]}}]
            });
            const stream = await target.createWritable();
            await stream.write(data);
            await stream.close();
            if (version === changeNumber) handle = target;
        }
        if (version === changeNumber) { dirty = false; snapshot(); }
    } catch (error) {
        if (error.name !== "AbortError") reportMessage("Save failed. Use File → Download project. "+error.message);
    }
}
async function readFile(file,target) {
    if (!file) return;
    try {
        if (file.size > 12000000) throw Error("Choose a file smaller than 12 MB.");
        const midi = /\.midi?$/i.test(file.name), native = /\.mt$/i.test(file.name);
        const score = native ? await file.text() : JSON.stringify(midi ?
            fromMidi(await file.arrayBuffer(),file.name.replace(/\.midi?$/i,"")) :
            await importNotation(new Uint8Array(await file.arrayBuffer())));
        if (replace(score,Number(midi),{handle:native?target:undefined}) && !native)
            reportMessage("Imported "+file.name+". Check timing, effects and fingering. Save as .mt to keep all edits.");
    } catch (error) { reportMessage("Could not open file. "+error.message); }
}
async function openFile(accept) {
    if (window.showOpenFilePicker) {
        try {
            const [target] = await showOpenFilePicker({types:[{description:"Score files",accept:{"application/octet-stream":accept.split(",")}}]});
            return await readFile(await target.getFile(),target);
        } catch (error) { if (error.name === "AbortError") return; }
    }
    element("file").accept = accept;
    element("file").click();
}
element("file").onchange = event => { readFile(event.target.files[0]); event.target.value = ""; };
element("save").onclick = ()=>save();