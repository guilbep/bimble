<script setup lang="ts">
// Keyboard shortcuts (ticket WEBNAV): the lab's key table (shell/keys.ts KEYS: Rust's shortcuts and the navigation's rows,
// docs/spec/navigation.md), as the native app's page shows it (home.c keys_dialog), and walk mode's keys.
import { KEYS, label } from "../shell/keys";
import { t } from "../i18n";
import { currentDialog } from ".";

type Key = Parameters<typeof t>[0];
const what = (r: (typeof KEYS)[number]): string => t((r.action ? `action.${r.action}` : `keys.effect.${r.effect}`) as Key);
const close = () => { currentDialog.value = null; };
</script>

<template>
  <div class="bb-dialog kd" role="dialog" aria-modal="true" :aria-label="t('keys.title')" data-bb="keys-dialog">
    <div class="head">
      <h2 class="disp">{{ t('keys.title') }}</h2>
      <span style="flex:1"></span>
      <button class="btn s" type="button" data-bb="keys-close" @click="close">{{ t('settings.close') }}</button>
    </div>
    <table>
      <tbody>
        <tr v-for="r in KEYS" :key="r.keys" :data-key="r.keys"><td class="mono">{{ label(r) }}</td><td>{{ what(r) }}</td></tr>
      </tbody>
    </table>
    <p class="note" data-bb="keys-walk">{{ t('keys.walkNote') }}</p>
    <p class="note">{{ t('keys.typingNote') }}</p>
  </div>
</template>

<style scoped>
.kd { width: min(560px, calc(100vw - 32px)); max-height: calc(100vh - 32px); overflow: auto; color: var(--bb-ink); }
.head { display: flex; align-items: center; gap: 10px; }
.disp { font-family: var(--bb-font-display); margin: 0; font-size: var(--bb-size-heading); font-weight: 700; }
table { border-collapse: collapse; width: 100%; }
td { padding: 4px 8px; border-bottom: 1px solid color-mix(in srgb, var(--bb-stone) 30%, transparent); vertical-align: top; }
.mono { font-family: var(--bb-font-data); white-space: nowrap; }
.note { margin: 0; font-size: var(--bb-size-small); color: var(--bb-stone); }
</style>
