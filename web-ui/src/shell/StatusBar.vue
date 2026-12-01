<script setup lang="ts">
import { stateRev, navStatus } from "../bimble"; // VIS2; WEBNAV: walk mode
import { computed } from "vue";
import { state, visibility, actions, runAction, pointer, status, placing, openViews, links } from "../bimble";
import { lang, setLang, t, type Lang } from "../i18n";
import { page } from "../pages";
import { dialog } from "../dialogs";
import { panel, currentPanel } from "../panels";
import { gpuSide, howToWebgpu, renderer, toggleRenderer, warmRenderer } from "../perf"; // GPU2: the renderer chip
import { linkDetail, linkGpu } from "../gl/linkmem"; // VIS2: links held at their proxies by the GPU budget
/** VIS2: the links drawn simplified while the links' GPU budget is reached (0: none, or the budget not reached). */
const simplified = computed(() => { const g = linkGpu.value; if (!g || g.used < g.budget) return 0; const d = linkDetail.value; return links().filter((k) => k.visible && d[k.name] === false).length; });
/** GPU2: the chip's title: the renderer, and what to do when WebGPU was asked and has no adapter. */
const chipTitle = (): string => { const h = renderer.asked === "webgpu" && renderer.using !== "WebGPU" ? howToWebgpu(renderer.reason) : null; return `${t("perf.chipTitle", { what: renderer.using })}${h ? ` \u2014 ${t(h)}` : ""}`; };

const langs: Lang[] = ["fr", "en"];
const preview = import.meta.env.VITE_CCORE === "1" ? `Preview, C core ${import.meta.env.VITE_CCORE_REV ?? "dev"} · openings drawn uncut (no boolean kernel in wasm)` : ""; // ticket PG1
// Linked models and reference plans shown now; re-read when the model or the views change.
const shownLinks = computed(() => { void stateRev.value; void openViews.value; return links().filter((k) => k.visible); });
// Each chip: a view mode read from `query("visibility")`; `undo` is the action its × runs, enabled as `query("actions")` says.
type Chip = { key: Parameters<typeof t>[0]; n: number; undo: string };
const enabled = (name: string) => actions.value.some((a) => a.name === name && a.enabled);
// The reference's "1 284 éléments · 0.4 s · 312 MB · au repos": visible elements, load time, memory, idle or fps.
const grouped = (n: number) => String(n).replace(/\B(?=(\d{3})+(?!\d))/g, " ");
const counts = (): string => {
  const s = status.value;
  if (!s) return "";
  const mb = Math.round((s.app_bytes || s.model_bytes) / 1048576);
  const rate = s.idle ? t("status.idle") : t("status.fps", { n: s.fps ?? 0 });
  return t("status.counts", { n: grouped(s.visible), s: (s.load_ms / 1000).toFixed(1), mb, rate });
};
// While placing: the hint keyed on kind and click step (Rust's `hint` is English only).
const placingHint = (): Parameters<typeof t>[0] | undefined => {
  const p = placing.value;
  if (p?.active && ((p.kind === "slab" && p.shape === "polygon") || p.kind === "raft")) return "placing.slab.polygon"; // CONC1: a raft too
  return p?.active ? `placing.${p.kind}.${p.points.length ? 1 : 0}` : undefined;
};
type Key = Parameters<typeof t>[0];
const hintText = (): string => {
  const h = dialog()?.hint ?? page()?.hint ?? panel()?.hint;
  if (typeof h === "function") { const r = h(); return typeof r === "string" ? r : t(r.key as Key, r.params); }
  if (h) return t(h as Key);
  const p = placingHint();
  if (p) return t(p);
  if (navStatus.value.walk !== null) return t("status.walk", { speed: navStatus.value.walk.toFixed(1) }); // WEBNAV: walk mode
  if (actions.value.find((a) => a.name === "draw_section")?.pressed) return t("vs.sectionHint"); // VIEWSHEET: the section tool
  // D2: on paper the reference shows the Dimension tool's hint; Rust has no "sheet tool active" state, so on paper at all.
  if (openViews.value.paper?.on) return t("onpaper.hint");
  if (state.value.selection.length && !page()) return t("shell.selectionHint");
  return t(planShown() ? "status.hintPlan" : "status.hint");
};
// The main view shows a plan (or a ceiling plan): a drag pans, there is no orbit (glviewport.ts, plan views).
const planShown = (): boolean => {
  const cur = openViews.value.current;
  return cur?.type === "view" && openViews.value.views.some((v) => v.id === cur.id && v.type === "plan");
};
const chips = (): Chip[] => {
  const v = visibility.value;
  if (!v) return [];
  const all: Chip[] = [
    { key: "status.sectionBox", n: v.section_box.on ? 1 : 0, undo: "section_box" },
    { key: "status.hiddenNow", n: v.hidden_now.count, undo: "clear_temporary" },
    { key: "status.isolatedNow", n: v.isolated_now.count, undo: "clear_temporary" },
    { key: "status.hiddenInView", n: v.hidden_in_view.count, undo: "show_all_in_view" },
    { key: "status.isolatedInView", n: v.isolated_in_view.count, undo: "show_all_in_view" },
  ];
  return all.filter((c) => c.n > 0);
};
</script>

<template>
  <!-- Reference: footer.status (D1). -->
  <footer class="status" data-bb="statusbar">
    <span class="hint" data-bb="status-hint">{{ hintText() }}</span>
    <span class="mono q coords" style="font-size:12px" data-bb="status-coords">{{ pointer?.text ?? "" }}</span>
    <span style="flex:1"></span>
    <!-- Reference: `.status > .chip`, a set of direct children; each carries the landmark, the check reads the first. -->
    <!-- Reference (B1): `.chip.c-n` "Placement : dalle" with ×; × runs `place_<kind>`, which toggles placing off. -->
    <span v-if="placing?.active" data-bb="status-chip" class="chip c-n">{{ t("placing.chip", { kind: t(`placing.kind.${placing.kind}`) }) }}<button
        type="button" class="cx" :aria-label="t('placing.stop')" :disabled="!enabled(`place_${placing.kind}`)"
        @click="runAction(`place_${placing.kind}`)"><svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M6 6l12 12M18 6 6 18"/></svg></button></span>
    <!-- Reference (D5): `.chip.c-n` "Standards ouverts" with ×; × closes the panel. -->
    <span v-if="currentPanel === 'standards'" data-bb="status-chip" class="chip c-n">{{ t("shell.standardsOpen") }}<button
        type="button" class="cx" :aria-label="t('shell.closePanel')" @click="currentPanel = null"><svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M6 6l12 12M18 6 6 18"/></svg></button></span>
    <span v-if="state.selection.length" data-bb="status-chip" class="chip c-p nx">{{ t(state.selection.length === 1 ? "status.selectedOne" : "status.selected", { n: state.selection.length }) }}</span>
    <span v-for="c in chips()" :key="c.key" data-bb="status-chip" class="chip c-n">{{ t(c.key, { n: c.n }) }}<button
        type="button" class="cx" :aria-label="t('status.undoChip')" :disabled="!enabled(c.undo)"
        @click="runAction(c.undo)"><svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M6 6l12 12M18 6 6 18"/></svg></button></span>
    <!-- Reference (B1): `.chip.c-s.nx` "Lié : Architecture", slate = linked models (ADR 0049); one per shown link. -->
    <span v-for="k in shownLinks" :key="k.id" data-bb="status-chip" class="chip c-s nx">{{ t("status.linked", { name: k.name.replace(/\.[^.]+$/, "") }) }}</span>
    <span v-if="simplified" class="chip c-n" data-bb="status-links-simplified" :title="t('status.linksSimplifiedTip')">{{ t("status.linksSimplified", { n: simplified, mb: Math.round((linkGpu?.budget ?? 0) / 1048576) }) }}</span>
    <span v-if="preview" class="mono q" style="font-size:12px" data-bb="status-preview">{{ preview }}</span>
    <span class="mono q" style="font-size:12px" data-bb="status-counts">{{ counts() }}</span>
    <!-- SIZE2: the end group never shrinks: what is before it (hint, coordinates, chips, counts) gives way first -->
    <span class="end" data-bb="status-end">
      <!-- GPU1 (ADR 0083): the performance panel, opt-in (also ?perf=1, File > Performance…, the palette); SIZE2: always
           reachable, an icon alone in a narrow window -->
      <button type="button" class="pf" data-bb="status-perf" :aria-pressed="currentPanel === 'performance'" :title="t('perf.openTitle')"
        :aria-label="t('perf.open')" @click="currentPanel = currentPanel === 'performance' ? null : 'performance'"><svg class="pfi" width="14"
          height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><path
          d="M4 18a8 8 0 1 1 16 0"/><path d="m12 18 4-6"/></svg><span class="pft">{{ t('perf.open') }}</span></button>
      <!-- GPU2: the renderer drawing now, one click from the other (live; the performance panel says more) -->
      <button type="button" class="pf rc" data-bb="status-renderer" :aria-pressed="gpuSide()" :title="chipTitle()"
        :aria-label="chipTitle()" @pointerenter="warmRenderer()" @click="toggleRenderer()">{{ renderer.using }}<span v-if="renderer.progress || (renderer.asked === 'webgpu' && renderer.using !== 'WebGPU')" class="rx" aria-hidden="true">*</span></button>
      <span class="seg" role="group" :aria-label="t('status.langGroup')" style="margin-left:4px" data-bb="status-lang">
        <button v-for="l in langs" :key="l" type="button" class="lg" :class="{ on: lang === l }"
          :aria-pressed="lang === l" :lang="l" :title="t(l === 'fr' ? 'status.langFr' : 'status.langEn')"
          @click="setLang(l)">{{ l.toUpperCase() }}</button>
      </span>
    </span>
  </footer>
</template>

<style scoped>
/* .status{display:flex;align-items:center;gap:8px;padding:4px 12px;background:#FFFFFF;border-top:1px solid #DDD6C8;font-size:13px;min-height:34px;flex-wrap:nowrap;white-space:nowrap} */
.status { display: flex; align-items: center; gap: var(--bb-space-2); padding: 4px 12px; background: var(--bb-sheet); border-top: var(--bb-border-hairline); font-size: var(--bb-size-small); min-height: 34px; flex-wrap: nowrap; white-space: nowrap; }
/* .status .hint{color:#141414;overflow:hidden;text-overflow:ellipsis;min-width:0;flex:0 1 auto} .status > *{flex-shrink:0} .status > .hint{flex-shrink:1} */
.status .hint { color: var(--bb-ink); overflow: hidden; text-overflow: ellipsis; min-width: 0; flex: 0 1 auto; }
.status > * { flex-shrink: 0; }
.status > .hint { flex-shrink: 1; }
/* .mono{font-family:'DM Mono',...} .status .q{color:#5C574D} */
.mono { font-family: var(--bb-font-data); }
.status .q { color: var(--bb-stone); }
/* Empty slot keeps the reference box: 47 DM Mono cells = "E 2'538'412.50 N 1'152'210.00 · 432.80 m (LV95)", one line high. */
.coords { min-width: 47ch; min-height: 1lh; }
/* .chip{padding:2px 4px 2px 10px;border-radius:999px;font-size:13px;display:inline-flex;gap:4px;align-items:center;white-space:nowrap;color:#141414;text-decoration:none} .chip.nx{padding-right:10px} */
.c-n { background: var(--bb-sunk); }
/* .chip .cx{width:18px;height:18px;border-radius:999px;display:inline-flex;align-items:center;justify-content:center} (a span there; a real button here, reset) */
.chip .cx { width: 18px; height: 18px; border-radius: var(--bb-radius-pill); display: inline-flex; align-items: center; justify-content: center; border: 0; padding: 0; background: none; color: inherit; font: inherit; cursor: pointer; }
/* disabled: .tool.off{color:#5C574D;opacity:.55} */
.chip .cx:disabled { color: var(--bb-stone); opacity: .55; cursor: default; }
.c-p { background: var(--bb-pink); }
/* .c-s{background:#6E88A3} (slate: linked models, ADR 0049) */
.c-s { background: var(--bb-slate); }
/* .seg{display:inline-flex;gap:2px;padding:2px;border-radius:999px;background:#EDE7DB} */
.seg { display: inline-flex; gap: 2px; padding: 2px; border-radius: var(--bb-radius-pill); background: var(--bb-sunk); }
/* .seg button{padding:2px 12px;border-radius:999px;color:#5C574D;text-decoration:none;font:inherit;font-size:13px;border:0;background:none;cursor:pointer;white-space:nowrap} */
.seg button { padding: 2px 12px; border-radius: var(--bb-radius-pill); color: var(--bb-stone); text-decoration: none; font: inherit; font-size: var(--bb-size-small); border: 0; background: none; cursor: pointer; white-space: nowrap; }
/* .lg{border:0;cursor:pointer;font-family:'DM Mono',monospace;font-size:12px;padding:2px 9px;border-radius:999px} (lower specificity than .seg button in the reference: kept for the same cascade) */
.lg { border: 0; cursor: pointer; font-family: var(--bb-font-data); font-size: 12px; padding: 2px 9px; border-radius: var(--bb-radius-pill); }
/* active: inline style="background:#141414;color:#F5F2EB" in the reference (= .seg .on) */
.seg .on { background: var(--bb-ink); color: var(--bb-on-ink); }
/* GPU1: the performance panel's button, quiet as the counts beside it */
.pf { border: 0; background: none; padding: 2px 6px; border-radius: var(--bb-radius-pill); color: var(--bb-stone); font: inherit; font-size: 12px; cursor: pointer; display: inline-flex; align-items: center; gap: 4px; }
.pf[aria-pressed="true"] { background: var(--bb-sunk); color: var(--bb-ink); }
/* GPU2: the renderer chip (DM Mono, as the counts); * : WebGPU asked and not drawing yet (or getting ready) */
.rc { font-family: var(--bb-font-data); }
.rc .rx { color: var(--bb-clay, #C06A41); }
/* SIZE2: the status bar never pushes its end group (Performance, language) out: everything before it may shrink
   (clipped with an ellipsis), the end group may not; the bar clips what is left */
.status { overflow: hidden; }
.status > :not(.end) { flex-shrink: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis; }
.status > .coords { flex: 0 1 47ch; min-width: 0; }
.status > .end { flex-shrink: 0; margin-left: auto; display: inline-flex; align-items: center; }
/* a narrow window: the button's icon alone (its name in aria-label and title) */
@media (max-width: 1100px) { .pft { display: none; } }
</style>
