// The machine's power state, printed by every measuring tool (ticket VIS2, 28 Nov 2026): on battery the same build answered
// a hide in 219-269 ms against 141-147 ms on mains. Never compare two runs taken in different power states.
//   import { powerState } from "./power.mjs";   const p = powerState();  // { source, profile, line, battery }
//   node ccore/tools/power.mjs                  prints the line (ci/run.sh's header)
// source: "mains", "battery" or "unknown" (Linux: /sys/class/power_supply, the Mains supply's `online`; the Apple silicon
// laptop's is macsmc-ac; a desktop with no battery is mains); profile: power-profiles-daemon's (powerprofilesctl get), else
// the ACPI platform profile, else "unknown".
import { execFileSync } from "node:child_process";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";

const read = (p) => { try { return readFileSync(p, "utf8").trim(); } catch { return null; } };

/** The power source and profile now, and a one-line description (with a warning on battery). */
export function powerState() {
  let source = "unknown";
  const dir = "/sys/class/power_supply";
  if (existsSync(dir)) {
    let mains = null, battery = false;
    for (const n of readdirSync(dir)) {
      const type = read(`${dir}/${n}/type`);
      if (type === "Mains") mains = (mains ?? false) || read(`${dir}/${n}/online`) === "1";
      if (type === "Battery") battery = true;
    }
    source = mains === true ? "mains" : mains === false ? "battery" : battery ? "battery" : "mains";
  }
  let profile = "unknown";
  try { profile = execFileSync("powerprofilesctl", ["get"], { encoding: "utf8", timeout: 2000, stdio: ["ignore", "pipe", "ignore"] }).trim() || "unknown"; } catch {
    profile = read("/sys/firmware/acpi/platform_profile") ?? "unknown";
  }
  const battery = source === "battery";
  const line = `power: ${source}, profile ${profile}${battery ? " (WARNING: on battery: times are slower than on mains; never compare runs taken in different power states)" : ""}`;
  return { source, profile, battery, line };
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) console.log(powerState().line);
