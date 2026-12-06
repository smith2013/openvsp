import type { AppConfigData, PortSpec, PortView, Status, TrafficEntry } from './types'

const BASE = '/api'

async function request<T>(url: string, init?: RequestInit): Promise<T> {
  const res = await fetch(url, init)
  if (!res.ok) {
    let message = res.statusText
    try {
      const body = await res.json()
      if (body && body.error) message = body.error
    } catch {
      /* ignore */
    }
    throw new Error(message)
  }
  return res.json() as Promise<T>
}

function jsonInit(method: string, body: unknown): RequestInit {
  return {
    method,
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body)
  }
}

export const api = {
  listPorts: () => request<PortView[]>(`${BASE}/ports`),
  getPort: (id: string) => request<PortView>(`${BASE}/ports/${encodeURIComponent(id)}`),
  createPort: (spec: PortSpec) =>
    request<PortView>(`${BASE}/ports`, jsonInit('POST', spec)),
  updatePort: (id: string, spec: PortSpec) =>
    request<PortView>(`${BASE}/ports/${encodeURIComponent(id)}`, jsonInit('PUT', spec)),
  deletePort: (id: string) =>
    request<{ removed: string }>(`${BASE}/ports/${encodeURIComponent(id)}`, { method: 'DELETE' }),
  listComPorts: () => request<string[]>(`${BASE}/com-ports`),
  getConfig: () => request<AppConfigData>(`${BASE}/config`),
  saveConfig: (config: AppConfigData) =>
    request<PortView[]>(`${BASE}/config`, jsonInit('PUT', config)),
  getStatus: () => request<Status>(`${BASE}/status`),
  send: (id: string, direction: string, dataBase64: string) =>
    request<{ sent: number }>(
      `${BASE}/ports/${encodeURIComponent(id)}/send`,
      jsonInit('POST', { direction, dataBase64 })
    ),
  traffic: (id: string, since = 0) =>
    request<TrafficEntry[]>(`${BASE}/ports/${encodeURIComponent(id)}/traffic?since=${since}`),
  trafficStreamUrl: (id: string) => `${BASE}/ports/${encodeURIComponent(id)}/traffic/stream`
}
