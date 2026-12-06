<script setup lang="ts">
import {
  NDataTable,
  NButton,
  NSpace,
  NTag,
  NIcon,
  NPopconfirm,
  NText,
  NEmpty
} from 'naive-ui'
import {
  CreateOutline,
  TrashOutline,
  TerminalOutline,
  DesktopOutline,
  GitNetworkOutline
} from '@vicons/ionicons5'
import { computed, h } from 'vue'
import type { DataTableColumns } from 'naive-ui'
import type { PortView } from '../types'

const props = defineProps<{ ports: PortView[]; loading: boolean }>()
const emit = defineEmits<{
  edit: [port: PortView]
  delete: [port: PortView]
  console: [port: PortView]
}>()

function stateType(state: string): 'success' | 'error' | 'warning' | 'default' {
  if (state === 'connected' || state === 'listening') return 'success'
  if (state === 'reconnecting') return 'warning'
  if (state === 'idle') return 'default'
  return 'error'
}

function stateLabel(state: string): string {
  switch (state) {
    case 'connected':
      return '연결됨'
    case 'listening':
      return '대기 중'
    case 'reconnecting':
      return '재연결 중'
    default:
      return '유휴'
  }
}

function serialSummary(p: PortView): string {
  return `${p.serial.baudRate} ${p.serial.dataBits}${p.serial.parity === 'NONE' ? 'N' : p.serial.parity[0]}${p.serial.stopBits}`
}

function fmtBytes(n: number): string {
  if (n < 1024) return `${n} B`
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`
  return `${(n / 1024 / 1024).toFixed(1)} MB`
}

const columns = computed<DataTableColumns<PortView>>(() => [
  {
    title: '유형',
    key: 'type',
    width: 80,
    render: (row) =>
      h(
        NTag,
        { type: row.type === 'VIRTUAL' ? 'info' : 'success', size: 'small' },
        { default: () => (row.type === 'VIRTUAL' ? '가상' : '실물') }
      )
  },
  {
    title: 'COM 이름',
    key: 'comName',
    width: 120,
    render: (row) =>
      h(
        NSpace,
        { size: 6, align: 'center' },
        {
          default: () => [
            h(NIcon, null, { default: () => h(row.type === 'VIRTUAL' ? GitNetworkOutline : DesktopOutline) }),
            h(NText, null, { default: () => row.comName ?? (row.type === 'VIRTUAL' ? '미확인' : '-') })
          ]
        }
      )
  },
  {
    title: '상태',
    key: 'state',
    width: 110,
    render: (row) =>
      h(NTag, { type: stateType(row.state), size: 'small' }, { default: () => stateLabel(row.state) })
  },
  { title: '시리얼', key: 'serial', width: 130, render: (row) => serialSummary(row) },
  {
    title: 'TCP',
    key: 'tcp',
    width: 220,
    render: (row) => `${row.tcp.mode}  ${row.tcp.host}:${row.tcp.port}`
  },
  {
    title: 'COM→TCP',
    key: 'comToTcp',
    width: 100,
    render: (row) => fmtBytes(row.comToTcpBytes)
  },
  {
    title: 'TCP→COM',
    key: 'tcpToCom',
    width: 100,
    render: (row) => fmtBytes(row.tcpToComBytes)
  },
  {
    title: '동작',
    key: 'actions',
    width: 200,
    render: (row) =>
      h(
        NSpace,
        { size: 8 },
        {
          default: () => [
            h(
              NButton,
              { size: 'small', quaternary: true, type: 'primary', onClick: () => emit('console', row) },
              {
                icon: () => h(NIcon, null, { default: () => h(TerminalOutline) }),
                default: () => '콘솔'
              }
            ),
            h(
              NButton,
              { size: 'small', quaternary: true, onClick: () => emit('edit', row) },
              {
                icon: () => h(NIcon, null, { default: () => h(CreateOutline) }),
                default: () => '편집'
              }
            ),
            h(
              NPopconfirm,
              { onPositiveClick: () => emit('delete', row) },
              {
                trigger: () =>
                  h(
                    NButton,
                    { size: 'small', quaternary: true, type: 'error' },
                    {
                      icon: () => h(NIcon, null, { default: () => h(TrashOutline) })
                    }
                  ),
                default: () => '삭제하시겠습니까?'
              }
            )
          ]
        }
      )
  }
])
</script>

<template>
  <n-data-table
    :columns="columns"
    :data="props.ports"
    :loading="props.loading"
    :bordered="false"
    :single-line="false"
  >
    <template #empty>
      <n-empty description="포트가 없습니다. '포트 추가'로 시작하세요." />
    </template>
  </n-data-table>
</template>
