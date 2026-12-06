<script setup lang="ts">
import { onMounted, ref } from 'vue'
import {
  NLayout,
  NLayoutSider,
  NLayoutHeader,
  NLayoutContent,
  NButton,
  NSpace,
  NTag,
  NText,
  NIcon,
  NCard,
  NStatistic,
  NGrid,
  NGi,
  NDrawer,
  NDrawerContent,
  useMessage
} from 'naive-ui'
import {
  RefreshOutline,
  SaveOutline,
  CloudDownloadOutline,
  MoonOutline,
  SunnyOutline,
  AddOutline
} from '@vicons/ionicons5'
import PortTable from '../components/PortTable.vue'
import PortEditor from '../components/PortEditor.vue'
import TrafficConsole from '../components/TrafficConsole.vue'
import { usePorts } from '../composables/usePorts'
import type { PortSpec, PortView } from '../types'

const props = defineProps<{ dark: boolean }>()
const emit = defineEmits<{ 'update:dark': [boolean] }>()

const message = useMessage()
const { ports, status, comPorts, config, loading, error, refresh, loadConfig, save, createPort, updatePort, deletePort } = usePorts()

const showEditor = ref(false)
const editing = ref<PortView | null>(null)
const showConsole = ref(false)
const consolePort = ref<PortView | null>(null)

async function onRefresh() {
  await refresh()
  if (error.value) message.error(error.value)
}

async function onLoad() {
  try {
    await loadConfig()
    await refresh()
    message.success('설정을 불러왔습니다')
  } catch (e) {
    message.error((e as Error).message)
  }
}

async function onSave() {
  try {
    await save()
    message.success('설정을 저장했습니다')
  } catch (e) {
    message.error((e as Error).message)
  }
}

function openCreate() {
  editing.value = null
  showEditor.value = true
}

function openEdit(port: PortView) {
  editing.value = port
  showEditor.value = true
}

async function onDelete(port: PortView) {
  try {
    await deletePort(port.id)
    message.success('포트를 삭제했습니다')
  } catch (e) {
    message.error((e as Error).message)
  }
}

function openConsole(port: PortView) {
  consolePort.value = port
  showConsole.value = true
}

async function onEditorSubmit(spec: PortSpec) {
  try {
    if (editing.value) {
      await updatePort(editing.value.id, spec)
      message.success('포트를 수정했습니다')
    } else {
      await createPort(spec)
      message.success('포트를 추가했습니다')
    }
    showEditor.value = false
  } catch (e) {
    message.error((e as Error).message)
  }
}

onMounted(onRefresh)
</script>

<template>
  <n-layout has-sider style="height: 100vh">
    <n-layout-sider bordered width="260" :native-scrollbar="false">
      <div style="padding: 20px 16px">
        <n-space align="center">
          <n-tag type="info" size="large" round>VSP</n-tag>
          <n-text strong style="font-size: 16px">OpenVSP 관리 콘솔</n-text>
        </n-space>
      </div>

      <n-grid :cols="2" :x-gap="8" style="padding: 0 16px">
        <n-gi>
          <n-card size="small" style="margin-bottom: 8px">
            <n-statistic label="포트" :value="status?.portCount ?? ports.length" />
          </n-card>
        </n-gi>
        <n-gi>
          <n-card size="small" style="margin-bottom: 8px">
            <n-statistic label="프로토콜" :value="status?.protocolVersion ?? '-'" />
          </n-card>
        </n-gi>
        <n-gi>
          <n-card size="small" style="margin-bottom: 8px">
            <n-statistic label="가상" :value="status?.virtualCount ?? 0" />
          </n-card>
        </n-gi>
        <n-gi>
          <n-card size="small" style="margin-bottom: 8px">
            <n-statistic label="실물" :value="status?.realCount ?? 0" />
          </n-card>
        </n-gi>
      </n-grid>

      <div style="padding: 16px">
        <n-text depth="3" style="font-size: 12px">
          가상 COM은 OpenVSP 드라이버 PDO, 실물 COM은 jSerialComm으로 TCP에 브리지됩니다.
        </n-text>
      </div>
    </n-layout-sider>

    <n-layout>
      <n-layout-header bordered style="height: 56px; display: flex; align-items: center; padding: 0 20px">
        <n-space>
          <n-button @click="openCreate" type="primary">
            <template #icon><n-icon><AddOutline /></n-icon></template>
            포트 추가
          </n-button>
          <n-button @click="onRefresh" :loading="loading">
            <template #icon><n-icon><RefreshOutline /></n-icon></template>
            새로고침
          </n-button>
          <n-button @click="onLoad">
            <template #icon><n-icon><CloudDownloadOutline /></n-icon></template>
            불러오기
          </n-button>
          <n-button @click="onSave" type="info">
            <template #icon><n-icon><SaveOutline /></n-icon></template>
            저장
          </n-button>
        </n-space>
        <div style="flex: 1" />
        <n-button quaternary circle @click="emit('update:dark', !props.dark)">
          <template #icon>
            <n-icon><component :is="props.dark ? SunnyOutline : MoonOutline" /></n-icon>
          </template>
        </n-button>
      </n-layout-header>

      <n-layout-content content-style="padding: 20px">
        <n-card title="포트 목록" :bordered="false">
          <PortTable
            :ports="ports"
            :loading="loading"
            @edit="openEdit"
            @delete="onDelete"
            @console="openConsole"
          />
        </n-card>
      </n-layout-content>
    </n-layout>

    <n-drawer v-model:show="showEditor" :width="480" placement="right">
      <n-drawer-content :title="editing ? '포트 편집' : '포트 추가'" closable>
        <PortEditor
          :editing="editing"
          :com-ports="comPorts"
          :initial-config="config"
          @submit="onEditorSubmit"
          @cancel="showEditor = false"
        />
      </n-drawer-content>
    </n-drawer>

    <n-drawer v-model:show="showConsole" :width="720" placement="right">
      <n-drawer-content :title="consolePort ? `트래픽 콘솔 — ${consolePort.comName ?? consolePort.id}` : ''" closable>
        <TrafficConsole v-if="consolePort" :port="consolePort" @close="showConsole = false" />
      </n-drawer-content>
    </n-drawer>
  </n-layout>
</template>
