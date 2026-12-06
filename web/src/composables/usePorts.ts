import { ref } from 'vue'
import { api } from '../api'
import type { AppConfigData, PortSpec, PortView, Status } from '../types'

const DEFAULT_DRIVER = {
  devicePath: '\\\\.\\OpenVSPControl',
  ioctlReadBufferBytes: 4096,
  ioctlWriteChunkBytes: 4096
}

export function usePorts() {
  const ports = ref<PortView[]>([])
  const status = ref<Status | null>(null)
  const comPorts = ref<string[]>([])
  const config = ref<AppConfigData | null>(null)
  const loading = ref(false)
  const error = ref<string | null>(null)

  async function refresh() {
    loading.value = true
    error.value = null
    try {
      const [p, s, c] = await Promise.all([api.listPorts(), api.getStatus(), api.listComPorts()])
      ports.value = p
      status.value = s
      comPorts.value = c
    } catch (e) {
      error.value = (e as Error).message
    } finally {
      loading.value = false
    }
  }

  async function loadConfig() {
    config.value = await api.getConfig()
    return config.value
  }

  async function save() {
    if (!config.value) await loadConfig()
    const data: AppConfigData = {
      driver: config.value?.driver ?? DEFAULT_DRIVER,
      http: config.value?.http ?? { port: 9191 },
      ports: ports.value.map(toSpec)
    }
    ports.value = await api.saveConfig(data)
    await refresh()
    return ports.value
  }

  function toSpec(v: PortView): PortSpec {
    return {
      id: v.id,
      type: v.type,
      comName: v.comName,
      serial: v.serial,
      tcp: v.tcp
    }
  }

  async function createPort(spec: PortSpec) {
    await api.createPort(spec)
    await refresh()
  }

  async function updatePort(id: string, spec: PortSpec) {
    await api.updatePort(id, spec)
    await refresh()
  }

  async function deletePort(id: string) {
    await api.deletePort(id)
    await refresh()
  }

  return {
    ports,
    status,
    comPorts,
    config,
    loading,
    error,
    refresh,
    loadConfig,
    save,
    toSpec,
    createPort,
    updatePort,
    deletePort
  }
}
