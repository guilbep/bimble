<script lang="ts">
export const hint = "perf.hint";
export const label = "perf.title";
</script>

<script setup lang="ts">
// The performance panel (ticket GPU1, ADR 0083): opt-in, from the status bar's "Performance" or
// `?perf=1` (`?panel=performance`). What it shows comes from perf.ts (the one source the lab tests
// and "Copy report" read too). While it is open the viewport waits for the GPU after each frame, so
// the frame times are draw-to-pixels. Nothing is sent anywhere; the report goes to the clipboard only.
import { onMounted, onUnmounted, shallowRef } from "vue";
import { state } from "../bimble";
import { lang, t } from "../i18n";
import { optimisations, type Optimisation } from "../optimisations"; // the owner's rule: every optimisation a setting, shown here
import { currentPanel } from ".";
import { adapterNames, chooseRenderer, gpuSide, warmRenderer, howToWebgpu, perfCompare, perfComparing, perfRecord, perfReport, perfSnapshot, perfWait, renderer, whyPlain, type FrameStats, type PerfSnapshot } from "../perf";
import { linkGpu } from "../gl/linkmem"; // SIZE3 (C)
import { diagnosticsText } from "../gl/navlog"; // WEBNAV: the navigation's last 60 s (the owner's phone)

const snap = shallowRef<PerfSnapshot>(perfSnapshot());
const names = shallowRef(false);
const note = shallowRef<string | null>(null);
const shownReport = shallowRef<string | null>(null);
let timer = 0;
onMounted(() => { perfWait(true); warmRenderer(); /* GPU2: the device checked ahead of the switch */ timer = window.setInterval(() => { snap.value = perfSnapshot(); }, 500); });
onUnmounted(() => { perfWait(false); clearInterval(timer); });

const ms = (x: number | null) => (x === null || !Number.isFinite(x) ? "–" : `${x < 10 ? x.toFixed(1) : Math.round(x)} ms`);
const mb = (x: number | null) => (x === null ? "–" : `${(x / 1048576).toFixed(1)} MB`);
const num = (x: number) => Math.round(x).toLocaleString();
const row = (s: FrameStats) => (s.n ? `${s.n} · ${ms(s.last)} · ${ms(s.median)} · ${ms(s.p95)}` : "–");
const adapterText = (s: PerfSnapshot) => {
  const a = s.adapter;
  if (!a) return t("perf.unknown");
  return adapterNames(a, " · ") || t("perf.unknown");
};
async function copy() {
  const text = perfReport(names.value, state.value.file);
  shownReport.value = null;
  try {
    await navigator.clipboard.writeText(text);
    note.value = t("perf.copied", { n: text.trimEnd().split("\n").length });
  } catch {
    note.value = t("perf.copyFailed");
    shownReport.value = text;
  }
  (window as unknown as { __bbPerfCopied?: string }).__bbPerfCopied = text; // the lab test reads what was copied
}
/** WEBNAV: "Copy diagnostics": the last 60 s of the 3D view's inputs, gestures, context losses and frames, and the device;
 *  text only, nothing of the model; to the clipboard (or shown below when the clipboard is refused). No network. */
async function copyDiagnostics() {
  const g = window.__bbGl;
  const text = diagnosticsText([`3D view: frames ${g?.frames ?? 0}, contexts lost ${g?.contextLost ?? 0}, restored ${g?.contextRestored ?? 0}; touch ${JSON.stringify(g?.nav.touch ?? null)}; zooms ${g?.nav.zooms ?? 0} (${g?.nav.clamped ?? 0} clamped, ${g?.nav.dollies ?? 0} dolly steps)`]);
  shownReport.value = null;
  try {
    await navigator.clipboard.writeText(text);
    note.value = t("perf.diagCopied", { n: text.split("\n").length });
  } catch {
    note.value = t("perf.copyFailed");
    shownReport.value = text;
  }
  (window as unknown as { __bbDiagCopied?: string }).__bbDiagCopied = text; // (the lab test reads what was copied)
}
// GPU2: the renderer switch (live; remembered in the setting `renderer`): what is asked, what draws, why not
const choose = (a: "webgl2" | "webgpu") => { const err = chooseRenderer(a); if (err) note.value = err; };
const liveAdapter = () => { // (the adapter of the renderer drawing now, not the last snapshot's)
  const a = renderer.using === "WebGPU" ? renderer.adapter : snap.value.adapter;
  return a ? `${adapterNames(a, " · ") || t("perf.unknown")}${a.software ? ` · ${t("perf.softwareShort")}` : ""}` : t("perf.unknown");
};
const why = () => whyPlain(renderer.using === "WebGPU" || renderer.asked !== "webgpu" ? null : renderer.reason);
const comparing = shallowRef<string | null>(null);
async function compare() { // GPU2: the same camera path on both renderers; the report then holds both blocks
  comparing.value = t("perf.comparing", { what: "" });
  await perfCompare((what) => { comparing.value = what ? t("perf.comparing", { what }) : null; });
  comparing.value = null;
  note.value = t("perf.compared");
}
// the Optimisations section: the registry's rows (other tickets add rows in their own modules)
const optTick = shallowRef(0);
const optLabel = (x: { fr: string; en: string }) => (lang.value === "fr" ? x.fr : x.en);
function setOpt(o: Optimisation, v: boolean | string | number) {
  const err = o.set(v);
  if (err) note.value = err;
  optTick.value++;
}
const optValue = (o: Optimisation) => { void optTick.value; void snap.value; return o.get(); };
function record() {
  perfRecord();
  snap.value = perfSnapshot();
}
</script>

<template>
  <div class="pf" data-bb="perf">
    <div style="display:flex;align-items:center;gap:8px">
      <span class="pn" style="margin:0" data-bb="perf-title">{{ t('perf.title') }}</span>
      <span style="flex:1"></span>
      <button type="button" class="cx" :aria-label="t('perf.closePanel')" data-bb="perf-close" @click="currentPanel = null"><svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><path d="M6 6l12 12M18 6 6 18"/></svg></button>
    </div>
    <!-- GPU2: the switch where he measures: live, remembered; what draws now, the adapter, and why WebGPU does not draw when asked -->
    <div class="sw" role="group" :aria-label="t('perf.switch')" data-bb="perf-switch">
      <button v-for="r in (['webgl2', 'webgpu'] as const)" :key="r" type="button" :class="{ on: gpuSide() === (r === 'webgpu') }"
        :aria-pressed="gpuSide() === (r === 'webgpu')" :data-bb="`perf-switch-${r}`" @click="choose(r)">{{ r === 'webgpu' ? 'WebGPU' : 'WebGL2' }}</button>
    </div>
    <div class="note" data-bb="perf-drawing">{{ t('perf.drawing', { what: renderer.using }) }}<template v-if="renderer.switchMs !== null && renderer.switchMs !== undefined"> · {{ t('perf.switched', { ms: ms(renderer.switchMs) }) }}</template></div>
    <div class="note mono" data-bb="perf-adapter-line">{{ liveAdapter() }}</div>
    <div v-if="renderer.progress" class="note" role="status" data-bb="perf-progress">{{ renderer.progress }}</div>
    <div v-if="why()" class="warn" data-bb="perf-why">{{ t(why()!.key, { what: why()!.what ?? '' }) }}</div>
    <div v-if="why() && howToWebgpu(renderer.reason)" class="note" data-bb="perf-how">{{ t(howToWebgpu(renderer.reason)!) }}</div>
    <div class="note">{{ t('perf.hint') }}</div>
    <dl class="kv">
      <dt>{{ t('perf.renderer') }}</dt>
      <dd data-bb="perf-renderer">{{ snap.renderer.using }} <span class="q">({{ t('perf.asked', { what: snap.renderer.asked === 'auto' ? t('perf.askedAuto') : snap.renderer.asked }) }})</span></dd>
      <dd v-if="snap.renderer.reason" class="q" data-bb="perf-fallback">{{ t('perf.fallback', { why: snap.renderer.reason }) }}</dd>
      <dt>{{ t('perf.adapter') }}</dt>
      <dd data-bb="perf-adapter">{{ adapterText(snap) }}</dd>
      <dd v-if="snap.adapter?.software" class="warn" data-bb="perf-software">{{ t('perf.software') }}</dd>
      <dd v-if="snap.adapter?.fillMpxS" class="q" data-bb="perf-fill">{{ t('perf.fill', { rate: num(snap.adapter.fillMpxS) }) }}</dd>
    </dl>
    <div class="sec">{{ t('perf.frames') }}<span v-if="snap.moving.n + snap.still.n > 0 && !snap.synced" class="q"> · {{ t('perf.notSynced') }}</span></div>
    <table class="t">
      <thead><tr><th></th><th class="r">{{ t('perf.cols') }}</th></tr></thead>
      <tbody>
        <tr><td>{{ t('perf.moving') }}</td><td class="r mono" data-bb="perf-moving">{{ row(snap.moving) }}</td></tr>
        <tr><td>{{ t('perf.still') }}</td><td class="r mono" data-bb="perf-still">{{ row(snap.still) }}</td></tr>
        <tr v-if="snap.capped.n"><td>{{ t('perf.capped') }}</td><td class="r mono" data-bb="perf-capped">{{ row(snap.capped) }}</td></tr>
      </tbody>
    </table>
    <div class="sec">{{ t('perf.lastFrame') }}</div>
    <dl class="kv two">
      <dt>{{ t('perf.triangles') }}</dt><dd class="mono" data-bb="perf-tris">{{ num(snap.tris) }}</dd>
      <dt>{{ t('perf.draws') }}</dt><dd class="mono" data-bb="perf-draws">{{ num(snap.draws) }}</dd>
      <dt>{{ t('perf.culled') }}</dt><dd class="mono">{{ num(snap.culled) }} / {{ num(snap.batches) }}</dd>
      <dt>{{ t('perf.proxies') }}</dt><dd class="mono">{{ num(snap.proxiesDrawn) }} ({{ num(snap.proxyTris) }})</dd>
      <!-- VIS1: draw only what can be seen: what the last frame left out; the ground truth taken by Record -->
      <template v-if="snap.hidden"><dt>{{ t('perf.hidden') }}</dt><dd class="mono" data-bb="perf-hidden">{{ num(snap.hidden.tris) }} △<span v-if="!snap.hidden.used" class="q"> · {{ t('perf.hiddenUnused') }}</span></dd></template>
      <template v-if="snap.truth"><dt>{{ t('perf.seen') }}</dt><dd class="mono" data-bb="perf-seen">{{ t('perf.seenText', { drawn: num(snap.truth.submitted), seen: num(snap.truth.seenTris), n: num(snap.truth.seen) }) }}</dd></template>
      <template v-if="snap.renderer.using === 'WebGPU'"><dt>{{ t('perf.gpuCull') }}</dt><dd>{{ snap.renderer.gpuCull ? t('perf.on') : t('perf.off') }}</dd></template>
    </dl>
    <div class="sec">{{ t('perf.memory') }}</div>
    <dl class="kv two">
      <dt>{{ t('perf.gpuBytes') }}</dt><dd class="mono" data-bb="perf-gpu-bytes">{{ mb(snap.gpuBytes) }}</dd>
      <template v-if="linkGpu"><dt>{{ t('perf.linkGpu') }}</dt><dd class="mono" data-bb="perf-link-gpu">{{ mb(linkGpu.used) }} / {{ mb(linkGpu.budget) }}</dd></template>
      <dt>{{ t('perf.jsHeap') }}</dt><dd class="mono">{{ mb(snap.jsHeap) }}</dd>
      <dt>{{ t('perf.wasm') }}</dt><dd class="mono">{{ mb(snap.wasmBytes) }}</dd>
    </dl>
    <div class="sec">{{ t('perf.model') }}</div>
    <dl class="kv two">
      <dt>{{ t('perf.elements') }}</dt><dd class="mono">{{ num(snap.elements) }} · {{ num(snap.triangles) }} △</dd>
      <dt>{{ t('perf.openPreview') }}</dt><dd class="mono" data-bb="perf-open-preview">{{ ms(snap.openToPreview) }}</dd>
      <dt>{{ t('perf.openFirst') }}</dt><dd class="mono">{{ ms(snap.openToFirst) }}</dd>
      <dt>{{ t('perf.openComplete') }}</dt><dd class="mono">{{ ms(snap.openToComplete) }}</dd>
    </dl>
    <template v-if="snap.links.length">
      <div class="sec">{{ t('perf.links') }}</div>
      <div v-for="(l, k) in snap.links" :key="k" class="note mono" data-bb="perf-link">{{ names ? l.name : `${k + 1}` }} · {{ num(l.elements) }} · {{ num(l.triangles) }} △ · {{ l.visible ? t('perf.linkShown') : t('perf.linkHidden') }}<template v-if="l.detail === true"> · {{ t('links.detailLoaded') }} ({{ ((l.gpuBytes ?? 0) / 1048576).toFixed(1) }} MB)</template><template v-else-if="l.detail === false"> · {{ t('links.proxiesOnly') }}</template></div>
    </template>
    <div class="sec" data-bb="perf-optimisations">{{ t('perf.optimisations') }}</div>
    <dl class="kv two">
      <template v-for="o in optimisations()" :key="o.key">
        <dt :title="o.hint ? optLabel(o.hint) : undefined">{{ optLabel(o.label) }}</dt>
        <dd :data-bb="`perf-opt-${o.key}`">
          <span v-if="o.applies && !o.applies()" class="q">{{ t('perf.optNotHere') }}</span>
          <input v-else-if="o.kind === 'toggle'" type="checkbox" :checked="optValue(o) === true" @change="setOpt(o, ($event.target as HTMLInputElement).checked)">
          <select v-else-if="o.kind === 'choice'" class="inp" :value="optValue(o)" @change="setOpt(o, typeof o.default === 'number' ? Number(($event.target as HTMLSelectElement).value) : ($event.target as HTMLSelectElement).value)">
            <option v-for="c in o.choices ?? []" :key="String(c.value)" :value="c.value">{{ optLabel(c.label) }}</option>
          </select>
          <input v-else type="number" class="inp" style="width:5em" :min="o.min" :max="o.max" :step="o.step" :value="optValue(o)" @change="setOpt(o, Number(($event.target as HTMLInputElement).value))">
          <span v-if="optValue(o) === o.off" class="q"> · {{ t('perf.off') }}</span>
        </dd>
      </template>
    </dl>
    <div class="sec">{{ t('perf.inputs') }}</div>
    <ol class="inputs" data-bb="perf-inputs">
      <li v-for="(i, k) in snap.inputs" :key="k" class="mono">{{ ms(i.ms) }} · {{ i.what }}</li>
      <li v-if="!snap.inputs.length" class="q" style="list-style:none">{{ t('perf.none') }}</li>
    </ol>
    <div v-if="comparing" class="note" role="status" data-bb="perf-comparing">{{ comparing }}</div>
    <div v-if="snap.recording" class="note" data-bb="perf-recording">{{ t('perf.recording') }}</div>
    <div v-else-if="snap.record" class="note" data-bb="perf-recorded">{{ t('perf.recorded', { s: snap.record.seconds, n: snap.record.moving.n + snap.record.still.n, m: ms(snap.record.moving.median) }) }}</div>
    <label class="note" style="display:flex;gap:6px;align-items:center"><input v-model="names" type="checkbox" data-bb="perf-names">{{ t('perf.names') }}</label>
    <div style="display:flex;gap:8px;flex-wrap:wrap">
      <button class="btn s" type="button" :disabled="snap.recording || !!comparing" data-bb="perf-record" @click="record">{{ t('perf.record') }}</button>
      <button class="btn s" type="button" :disabled="snap.recording || !!comparing || perfComparing()" data-bb="perf-compare" :title="t('perf.compareTitle')" @click="compare">{{ t('perf.compare') }}</button>
      <button class="btn p" type="button" data-bb="perf-copy" @click="copy">{{ t('perf.copy') }}</button>
      <button class="btn s" type="button" data-bb="perf-diag" :title="t('perf.diagTitle')" @click="copyDiagnostics">{{ t('perf.diag') }}</button>
    </div>
    <div v-if="note" class="note" role="status" data-bb="perf-note">{{ note }}</div>
    <textarea v-if="shownReport" class="inp mono" readonly rows="10" :value="shownReport" data-bb="perf-report"></textarea>
    <div class="note q">{{ t('perf.private') }}</div>
  </div>
</template>

<style scoped>
.pf { display: flex; flex-direction: column; gap: 8px; height: 100%; overflow-y: auto; font-size: var(--bb-size-small); }
.pn { font-weight: 600; font-size: var(--bb-size-body, 15px); }
.sec { font-weight: 600; margin-top: 6px; }
.note { color: var(--bb-stone); }
.q { color: var(--bb-stone); }
.warn { color: var(--bb-clay, #C06A41); font-weight: 600; }
.mono { font-family: var(--bb-font-data); }
.kv { display: grid; grid-template-columns: 1fr; gap: 2px; margin: 0; }
.kv dt { color: var(--bb-stone); }
.kv dd { margin: 0 0 4px 0; overflow-wrap: anywhere; }
.kv.two { grid-template-columns: auto 1fr; column-gap: 12px; }
.kv.two dd { text-align: right; margin: 0; }
.t { width: 100%; border-collapse: collapse; }
.t td, .t th { padding: 2px 4px; text-align: left; font-weight: normal; }
.t .r { text-align: right; }
.inputs { margin: 0; padding-left: 20px; }
.cx { width: 22px; height: 22px; border: 0; padding: 0; background: none; color: inherit; cursor: pointer; display: inline-flex; align-items: center; justify-content: center; border-radius: var(--bb-radius-pill); }
textarea { width: 100%; font-size: 11px; }
/* GPU2: the renderer switch (two states, the status bar's segmented look) */
.sw { display: inline-flex; gap: 2px; padding: 2px; border-radius: var(--bb-radius-pill); background: var(--bb-sunk); align-self: flex-start; }
.sw button { padding: 3px 14px; border-radius: var(--bb-radius-pill); border: 0; background: none; color: var(--bb-stone); font: inherit; font-family: var(--bb-font-data); cursor: pointer; }
.sw .on { background: var(--bb-ink); color: var(--bb-on-ink); }
</style>
