<script setup lang="ts">
import { computed, reactive, watch } from 'vue'
import {
  NForm,
  NFormItem,
  NInput,
  NInputNumber,
  NSelect,
  NButton,
  NSpace,
  NRadioGroup,
  NRadio,
  NDivider,
  NText
} from 'naive-ui'
import type { AppConfigData, PortSpec, PortView } from '../types'

const props = defineProps<{
  editing: PortView | null
  comPorts: string[]
  initialConfig: AppConfigData | null
}>()
const emit = defineEmits<{ submit: [spec: PortSpec]; cancel: [] }>()

const parityOptions = ['NONE', 'ODD', 'EVEN', 'MARK', 'SPACE'].map((v) => ({ label: v, value: v }))
const flowOptions = ['NONE', 'RTS_CTS', 'XON_XOFF'].map((v) => ({ label: v, value: v }))
const dataBitsOptions = [5, 6, 7, 8].map((v) => ({ label: `${v}`, value: v }))
const stopBitsOptions = [1, 2].map((v) => ({ label: `${v}`, value: v }))

const form = reactive<PortSpec>({
  type: 'VIRTUAL',
  comName: null,
  serial: { baudRate: 9600, dataBits: 8, stopBits: 1, parity: 'NONE', flowControl: 'NONE' },
  tcp: {
    mode: 'SERVER',
    host: '127.0.0.1',
    port: 9100,
    connectTimeoutMillis: 5000,
    reconnectMillis: 3000,
    socketBufferBytes: 65536
  }
})

function reset() {
  const src = props.editing
  form.type = src?.type ?? 'VIRTUAL'
  form.comName = src?.comName ?? null
  form.serial = src
    ? { ...src.serial }
    : { baudRate: 9600, dataBits: 8, stopBits: 1, parity: 'NONE', flowControl: 'NONE' }
  form.tcp = src
    ? { ...src.tcp }
    : {
        mode: 'SERVER',
        host: '127.0.0.1',
        port: 9100,
        connectTimeoutMillis: 5000,
        reconnectMillis: 3000,
        socketBufferBytes: 65536
      }
  delete form.id
}

watch(() => props.editing, reset, { immediate: true })

const isReal = computed(() => form.type === 'REAL')
const title = computed(() => (props.editing ? '수정' : '추가'))

function submit() {
  emit('submit', JSON.parse(JSON.stringify(form)) as PortSpec)
}
</script>

<template>
  <n-form label-placement="top">
    <n-form-item label="포트 유형">
      <n-radio-group v-model:value="form.type">
        <n-space>
          <n-radio value="VIRTUAL">가상 COM (OpenVSP)</n-radio>
          <n-radio value="REAL">실물 COM</n-radio>
        </n-space>
      </n-radio-group>
    </n-form-item>

    <n-form-item v-if="isReal" label="물리 COM 포트">
      <n-select
        v-model:value="form.comName"
        :options="props.comPorts.map((c) => ({ label: c, value: c }))"
        placeholder="COM 포트를 선택하세요"
        filterable
        tag
      />
    </n-form-item>

    <n-divider title-placement="left">시리얼 설정</n-divider>

    <n-form-item label="보레이트 (baud)">
      <n-input-number v-model:value="form.serial.baudRate" :min="50" :max="4000000" style="width: 100%" />
    </n-form-item>
    <n-form-item label="데이터 비트">
      <n-select v-model:value="form.serial.dataBits" :options="dataBitsOptions" />
    </n-form-item>
    <n-form-item label="스톱 비트">
      <n-select v-model:value="form.serial.stopBits" :options="stopBitsOptions" />
    </n-form-item>
    <n-form-item label="패리티">
      <n-select v-model:value="form.serial.parity" :options="parityOptions" />
    </n-form-item>
    <n-form-item label="흐름 제어">
      <n-select v-model:value="form.serial.flowControl" :options="flowOptions" />
    </n-form-item>

    <n-divider title-placement="left">TCP 매핑</n-divider>

    <n-form-item label="모드">
      <n-radio-group v-model:value="form.tcp.mode">
        <n-space>
          <n-radio value="SERVER">서버 (수신 대기)</n-radio>
          <n-radio value="CLIENT">클라이언트 (접속)</n-radio>
        </n-space>
      </n-radio-group>
    </n-form-item>
    <n-form-item label="호스트">
      <n-input v-model:value="form.tcp.host" placeholder="127.0.0.1" />
    </n-form-item>
    <n-form-item label="포트">
      <n-input-number v-model:value="form.tcp.port" :min="1" :max="65535" style="width: 100%" />
    </n-form-item>
    <n-form-item label="연결 타임아웃 (ms)">
      <n-input-number v-model:value="form.tcp.connectTimeoutMillis" :min="100" style="width: 100%" />
    </n-form-item>
    <n-form-item label="재연결 간격 (ms)">
      <n-input-number v-model:value="form.tcp.reconnectMillis" :min="100" style="width: 100%" />
    </n-form-item>
    <n-form-item label="소켓 버퍼 (bytes)">
      <n-input-number v-model:value="form.tcp.socketBufferBytes" :min="1024" style="width: 100%" />
    </n-form-item>

    <n-text v-if="!isReal" depth="3" style="font-size: 12px">
      가상 COM의 시리얼 값은 기본값/메타데이터로 저장되며, 실제 회선 상태는 시리얼 앱의 SetCommState가 우선합니다.
    </n-text>

    <div style="margin-top: 20px">
      <n-space justify="end">
        <n-button @click="emit('cancel')">취소</n-button>
        <n-button type="primary" @click="submit">{{ title }}</n-button>
      </n-space>
    </div>
  </n-form>
</template>
