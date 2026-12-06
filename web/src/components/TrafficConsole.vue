<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, ref } from 'vue'
import {
  NButton,
  NSpace,
  NInput,
  NRadioGroup,
  NRadio,
  NSwitch,
  NTag,
  NIcon,
  NScrollbar,
  useMessage
} from 'naive-ui'
import { SendOutline, TrashOutline } from '@vicons/ionicons5'
import { api } from '../api'
import type { Direction, PortView, TrafficEntry } from '../types'

const props = defineProps<{ port: PortView }>()
const emit = defineEmits<{ close: [] }>()

const message = useMessage()
const entries = ref<TrafficEntry[]>([])
const direction = ref<Direction>('TCP_TO_COM')
const payload = ref('')
const hexMode = ref(true)
const hexOnly = ref(false)
let eventSource: EventSource | null = null

const sorted = computed(() => [...entries.value].reverse())

function connect() {
  closeStream()
  eventSource = new EventSource(api.trafficStreamUrl(props.port.id))
  eventSource.onmessage = (ev) => {
    try {
      const entry = JSON.parse(ev.data) as TrafficEntry
      entries.value.push(entry)
      if (entries.value.length > 500) entries.value = entries.value.slice(-500)
    } catch {
      /* ignore */
    }
  }
}

function closeStream() {
  if (eventSource) {
    eventSource.close()
    eventSource = null
  }
}

function encodePayload(): string {
  if (hexOnly.value) {
    const cleaned = payload.value.replace(/\s+/g, '')
    const bytes = new Uint8Array(cleaned.length / 2)
    for (let i = 0; i < cleaned.length; i += 2) {
      bytes[i / 2] = parseInt(cleaned.substring(i, i + 2), 16)
    }
    return btoa(String.fromCharCode(...bytes))
  }
  return btoa(unescape(encodeURIComponent(payload.value)))
}

async function send() {
  try {
    const dataBase64 = encodePayload()
    const result = await api.send(props.port.id, direction.value, dataBase64)
    message.success(`${result.sent} 바이트 전송`)
  } catch (e) {
    message.error((e as Error).message)
  }
}

function clear() {
  entries.value = []
}

function dirLabel(d: Direction): string {
  return d === 'COM_TO_TCP' ? 'COM → TCP' : 'TCP → COM'
}

onMounted(connect)
onBeforeUnmount(closeStream)
</script>

<template>
  <div>
    <n-space vertical size="large">
      <n-space align="center">
        <n-tag :type="props.port.bound ? 'success' : 'warning'" size="small">
          {{ props.port.bound ? '바운드' : '미바운드' }}
        </n-tag>
        <n-tag size="small">TCP {{ props.port.tcp.mode }}</n-tag>
        <n-text depth="3">COM→TCP {{ props.port.comToTcpBytes }} B · TCP→COM {{ props.port.tcpToComBytes }} B</n-text>
      </n-space>

      <div>
        <n-space align="center">
          <n-radio-group v-model:value="direction" size="small">
            <n-space>
              <n-radio value="TCP_TO_COM">TCP→COM</n-radio>
              <n-radio value="COM_TO_TCP">COM→TCP</n-radio>
            </n-space>
          </n-radio-group>
          <n-switch v-model:value="hexOnly" size="small">
            <template #checked>HEX</template>
            <template #unchecked>ASCII</template>
          </n-switch>
        </n-space>
        <n-space style="margin-top: 8px">
          <n-input
            v-model:value="payload"
            :placeholder="hexOnly ? '예: 48 65 6C 6C 6F' : '전송할 문자열'"
            style="flex: 1"
          />
          <n-button type="primary" @click="send">
            <template #icon><n-icon><SendOutline /></n-icon></template>
            전송
          </n-button>
          <n-button @click="clear">
            <template #icon><n-icon><TrashOutline /></n-icon></template>
          </n-button>
        </n-space>
      </div>

      <n-scrollbar style="max-height: 60vh">
        <div style="font-family: 'Consolas', 'Cascadia Mono', monospace; font-size: 12px">
          <div v-for="e in sorted" :key="e.seq" style="padding: 4px 0; border-bottom: 1px solid rgba(128,128,128,0.15)">
            <n-space :size="8" align="center">
              <n-tag :type="e.direction === 'COM_TO_TCP' ? 'info' : 'warning'" size="tiny">
                {{ dirLabel(e.direction) }}
              </n-tag>
              <n-text depth="3">{{ new Date(e.ts).toLocaleTimeString() }}</n-text>
              <n-text depth="3">#{{ e.seq }} ({{ e.length }}B)</n-text>
            </n-space>
            <div style="margin-top: 2px">
              <div v-if="hexMode" style="word-break: break-all">{{ e.hex }}</div>
              <div v-else style="word-break: break-all">{{ e.ascii }}</div>
            </div>
          </div>
        </div>
      </n-scrollbar>
    </n-space>
  </div>
</template>
