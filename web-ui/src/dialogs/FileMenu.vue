<script lang="ts">
export const hint = "filemenu.hint";
</script>

<script setup lang="ts">
// Screen A2, File menu (wireframes v01 fr/FileMenu.html). Each entry runs one egui action by name (`query("actions")`).
import { actions, query, state } from "../bimble";
import { act, can } from "../shell/send";
import { t } from "../i18n";
import type * as copy from "../i18n/parts/filemenu";
import { currentDialog } from ".";
import { currentPanel } from "../panels"; // SIZE2
import { HIDE_NOT_AVAILABLE, has, notYetAction } from "../shell/capability"; // FAKE1
import { exportFormat } from "./Export.vue"; // DXF1
import { shortcutFor } from "../shell/keys";
import { copyText, modelLink } from "../openurl"; // URL1

type Key = keyof typeof copy.fr;
const tx = (k: Key) => t(k);

// Icon paths copied from the reference.
const NEW = '<path d="M5 3h10l4 4v14H5z"/><path d="M12 10v6M9 13h6"/>';
const UP = '<path d="M12 15V3"/><path d="m7 8 5-5 5 5"/><path d="M5 13v8h14v-8"/>';
const INFO = '<circle cx="12" cy="12" r="8.5"/><path d="M12 11v5"/><path d="M12 8h.01"/>';

// KEY1: the shortcut shown is the key table's (shell/keys.ts, Rust's): none for Open, Print, Settings (Rust has none).
interface Entry { key: Key; icon: string; action?: string; missing?: string; dialog?: string; format?: "dxf"; cap?: string; panel?: string; copy?: true }
const sections: { title: Key; entries: Entry[] }[] = [
  { title: "filemenu.files", entries: [
    { key: "filemenu.new", icon: NEW, action: "new" },
    { key: "filemenu.open", icon: '<path d="M3 7h6l2 2h10v10H3z"/><path d="M3 7V5h6"/>', action: "open" },
    { key: "filemenu.importIfc", icon: '<path d="M12 3v12"/><path d="m7 10 5 5 5-5"/><path d="M5 13v8h14v-8"/>', action: "import_ifc" },
    { key: "filemenu.convert", icon: NEW, action: "convert_open" },
    { key: "filemenu.save", icon: '<path d="M5 4h11l3 3v13H5z"/><path d="M8 4v5h7V4"/><rect x="8" y="13" width="8" height="5"/>', action: "save" },
    // ---- FS1: Save as (not a ribbon action: enabled with an editable model, calls.c action_enabled) ----
    { key: "filemenu.saveAs", icon: '<path d="M5 4h11l3 3v13H5z"/><path d="M8 4v5h7V4"/><path d="M12 13v5M9.5 15.5h5"/>', action: "save_as" },
    // ---- end FS1 ----
    // FIXUI: Close the model (the shell's `close`: asks first with unsaved changes; calls.c HIDDEN_ACTIONS)
    { key: "filemenu.close", icon: '<path d="M5 3h10l4 4v14H5z"/><path d="m9.5 11.5 5 5M14.5 11.5l-5 5"/>', action: "close" },
  ] },
  { title: "filemenu.share", entries: [
    { key: "filemenu.shareView", icon: '<circle cx="6" cy="12" r="2.2"/><circle cx="17" cy="6" r="2.2"/><circle cx="17" cy="18" r="2.2"/><path d="m8 11 7-4M8 13l7 4"/>', action: "share_for_viewing" },
    { key: "filemenu.ifc4", icon: UP, action: "export_ifc4" },
    { key: "filemenu.ifc2x3", icon: UP, action: "export_ifc2x3" },
    // URL1 (ADR 0086): the link of a model opened from a link (#open=…), shown only then
    { key: "filemenu.copyLink", icon: '<path d="M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1"/><path d="M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1"/>', copy: true },
  ] },
  { title: "filemenu.paper", entries: [
    // Print and export opens screen D4 (dialogs/Export.vue).
    { key: "filemenu.print", icon: '<path d="M7 9V4h10v5"/><rect x="4" y="9" width="16" height="7" rx="1"/><path d="M7 14h10v6H7z"/>', dialog: "export" },
    // egui "Export view… (PDF, SVG)".
    { key: "filemenu.exportView", icon: UP, action: "on_paper" },
    // DXF1: the same dialog, on "This view" and DXF (ADR 0082)
    { key: "filemenu.exportViewDxf", icon: UP, action: "on_paper", format: "dxf", cap: "export_dxf" }, // data-bb file-menu-on_paper, data-format dxf
  ] },
  { title: "filemenu.project", entries: [
    { key: "filemenu.projectInfo", icon: INFO, action: "project" },
    { key: "filemenu.history", icon: '<path d="M4 12a8 8 0 1 0 2.4-5.7L4 8"/><path d="M4 4v4h4"/><path d="M12 8v4l3 2"/>', action: "history" },
    // SIZE2: the performance panel (also the status bar's button and the palette)
    { key: "filemenu.performance", icon: '<path d="M4 18a8 8 0 1 1 16 0"/><path d="m12 18 4-6"/>', panel: "performance" },
    { key: "filemenu.settings", icon: '<circle cx="12" cy="12" r="3"/><path d="M12 2v3M12 19v3M2 12h3M19 12h3M4.9 4.9l2.1 2.1M17 17l2.1 2.1M4.9 19.1 7 17M17 7l2.1-2.1"/>', action: "settings" },
    { key: "filemenu.keys", icon: '<rect x="3" y="6" width="18" height="12" rx="2"/><path d="M7 10h1M11 10h1M15 10h1M8 14h8"/>', dialog: "keys" }, // WEBNAV: the key table
    { key: "filemenu.about", icon: INFO, action: "about" },
  ] },
];

// The lab's own screens (shell/machine.ts): enabled where the shell has a row for them, not by `actions`.
const SCREENS: Record<string, string> = { project: "project-info", history: "history" };
// FAKE1: the core enables project and history now (ACT1): a screen entry needs its action too (not for a read-only file).
const enabledNow = (name: string) => actions.value.some((a) => a.name === name && a.enabled);
const on = (name?: string) => !!name && (name === "save_as" ? editable() /* FS1 */ : name === "close" ? state.value.file !== null && can({ do: "close" }) /* FIXUI */ : name in SCREENS ? can({ do: "showPage", page: SCREENS[name]! }) && enabledNow(name) : enabledNow(name));
// ---- FAKE1: an entry whose action this core does not serve (shell/capability.ts): greyed with a "not yet" tooltip ----
const notYet = (e: Entry) => (!!e.action && notYetAction(e.action)) || (!!e.cap && !has(e.cap));
// ---- end FAKE1 ----
// PAPER1: a "not yet" entry is greyed even when the core enables its action (the viewer-only wasm keeps Rust's
// enable rules and refuses the run: on_paper).
// A refusal of the session is shown (the shell's error state), not only logged.
// FS1: save_as is not in `query("actions")`; an editable model has it (calls.c action_enabled).
function editable(): boolean {
  void state.value;
  try { return query<{ editable?: boolean }>("state").editable === true; } catch { return false; }
}
/** SIZE2: a panel of the lab (the performance panel), as the status bar's button opens it. */
function openPanel(name: string) {
  currentDialog.value = null;
  currentPanel.value = name;
}
/** URL1: File -> Copy link. */
function copyLink() {
  currentDialog.value = null;
  if (modelLink.value) void copyText(modelLink.value);
}
function run(name?: string, format?: "dxf") {
  currentDialog.value = null;
  exportFormat.value = format ?? null; // DXF1
  if (name) act(name);
}
</script>

<template>
  <div class="bb-menu fm" role="menu" :aria-label="tx('filemenu.label')" data-bb="file-menu">
    <template v-for="s in sections" :key="s.title">
      <div class="eyebrow">{{ tx(s.title) }}</div>
      <button v-for="e in s.entries.filter((x) => !(HIDE_NOT_AVAILABLE && notYet(x)) && (!x.copy || modelLink))" :key="e.key" class="ti" type="button" role="menuitem"
        :disabled="!e.dialog && !e.panel && !e.copy && (!on(e.action) || notYet(e))" :data-missing="e.missing" :data-bb="e.copy ? 'file-menu-copy-link' : `file-menu-${e.action ?? e.dialog ?? e.panel ?? e.missing}`" :data-format="e.format"
        :data-not-yet="notYet(e) ? '' : undefined" :title="e.copy ? modelLink ?? undefined : notYet(e) ? t('na.tooltip', { name: tx(e.key) }) : undefined"
        @click="e.copy ? copyLink() : e.dialog ? (currentDialog = e.dialog) : e.panel ? openPanel(e.panel) : run(e.action, e.format)">
        <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" v-html="e.icon"></svg>
        <span style="flex:1">{{ tx(e.key) }}</span><span class="mono" data-bb="file-menu-kbd">{{ shortcutFor(e.action) }}</span>
      </button>
    </template>
    <div class="sep"></div>
    <!-- Exit closes the desktop app; the web has no window to close. -->
    <button class="ti" type="button" role="menuitem" style="gap:6px" disabled data-missing="quit-on-web" data-bb="file-menu-quit">
      <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M6 6l12 12M18 6 6 18"/></svg>
      <span>{{ tx('filemenu.quit') }}</span>
    </button>
  </div>
</template>

<style scoped>
/* style="position:absolute;left:62px;top:44px;width:380px;background:#FFFFFF;border:1px solid #5C574D;border-radius:16px;padding:6px 6px 8px;display:flex;flex-direction:column" */
.fm { position: absolute; left: 62px; top: 44px; width: 380px; padding: 6px 6px 8px; display: flex; flex-direction: column; }
/* .eyebrow{font-family:'DM Mono',monospace;font-size:12px;letter-spacing:.08em;text-transform:uppercase;color:#5C574D} style="padding:8px 12px 2px" */
.eyebrow { font-family: 'DM Mono', monospace; font-size: var(--bb-size-eyebrow); letter-spacing: var(--bb-tracking-eyebrow); text-transform: uppercase; color: var(--bb-stone); padding: 8px 12px 2px; }
/* .ti{display:flex;gap:6px;align-items:center;padding:2px 6px;border-radius:8px;color:#141414;text-decoration:none;font-size:13.5px;line-height:20px;white-space:nowrap} style="padding:5px 12px;gap:10px" (an <a> there) */
.ti { display: flex; gap: 10px; align-items: center; padding: 5px 12px; border-radius: var(--bb-radius-sm); color: var(--bb-ink); font: inherit; font-size: 13.5px; line-height: 20px; white-space: nowrap; border: 0; background: none; text-align: left; cursor: pointer; }
.ti:hover { background: var(--bb-sunk); }
.ti:focus-visible { outline: var(--bb-focus); outline-offset: 2px; }
/* Unavailable: .tool.off{color:#5C574D;opacity:.55} */
.ti:disabled { color: var(--bb-stone); opacity: .55; cursor: default; background: none; }
/* style="font-size:11.5px;color:#5C574D" */
.mono { font-family: 'DM Mono', monospace; font-size: 11.5px; color: var(--bb-stone); }
/* style="border-top:1px solid #EDE7DB;margin:6px 0" */
.sep { border-top: 1px solid var(--bb-sunk); margin: 6px 0; }
</style>
