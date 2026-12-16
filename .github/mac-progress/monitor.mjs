import {spawn,execFileSync} from "node:child_process";
import {writeFileSync} from "node:fs";
import {join} from "node:path";
const phase = process.env.INPUT_PHASE;
const arch = execFileSync("uname",["-m"],{encoding:"utf8"}).trim();
const command = "bash";
const args = phase==="probe" ? ["-c","exit 0"] :
  ["build_release_macos.sh",...(phase==="app" ? ["-s","-n","-x"] : ["-dx"]),"-a",arch,"-t","11.0"];
if (!["deps","app","probe"].includes(phase) || !command) throw Error("missing build command");
const root = process.env.RUNNER_TEMP || process.cwd();
const file = join(root, phase + "-status.json");
const started = Date.now();
let sample = 0, publishing;
async function report(done=false) {
  try {
    const paths = execFileSync("find", [phase==="deps"?"deps/build":"build","-name","*.o"], {
      encoding:"utf8", maxBuffer:32*1024*1024, stdio:["ignore","pipe","ignore"]
    }).split("\n").filter(Boolean);
    const status = {phase, utc:new Date().toISOString(), seconds: Math.floor((Date.now()-started)/1000),
      objects:paths.length, occt:paths.filter(x=>x.includes("dep_OCCT-build/")).length};
    console.log(JSON.stringify(status));
    if (!done && sample++ % 6 !== 0) return;
    if (publishing) return;
    writeFileSync(file, JSON.stringify(status)+"\n");
    if (!process.env.ACTIONS_RUNTIME_TOKEN) throw Error("artifact service unavailable");
    const {DefaultArtifactClient} = await import("@actions/artifact");
    const name = ["progress",process.env.GITHUB_RUN_ATTEMPT,phase,Date.now(),paths.length,"objects",status.occt,"OCCT"].join("-");
    publishing = new DefaultArtifactClient().uploadArtifact(name,[file],root,{retentionDays:1});
    try { await publishing; } finally { publishing = undefined; }
  } catch (e) { console.warn("Progress snapshot unavailable:",e.message); if(phase==="probe")process.exitCode=1; }
}
const env = {...process.env};
for(const key of ["ACTIONS_RUNTIME_TOKEN","ACTIONS_RESULTS_URL","ACTIONS_RUNTIME_URL"]) delete env[key];
const child=spawn(command,args,{stdio:"inherit",env});
const timer=setInterval(report,90000);
child.once("exit",async code=>{
  clearInterval(timer);
  process.exitCode=code ?? 1;
  await report(true);
});
