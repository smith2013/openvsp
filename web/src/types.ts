export type PortType = 'VIRTUAL' | 'REAL'
export type Parity = 'NONE' | 'ODD' | 'EVEN' | 'MARK' | 'SPACE'
export type FlowControl = 'NONE' | 'RTS_CTS' | 'XON_XOFF'
export type TcpMode = 'CLIENT' | 'SERVER'
export type Direction = 'COM_TO_TCP' | 'TCP_TO_COM'

export interface SerialConfig {
  baudRate: number
  dataBits: number
  stopBits: number
  parity: Parity
  flowControl: FlowControl
}

export interface TcpConfig {
  mode: TcpMode
  host: string
  port: number
  connectTimeoutMillis: number
  reconnectMillis: number
  socketBufferBytes: number
}

export interface PortSpec {
  id?: string
  type: PortType
  comName?: string | null
  serial: SerialConfig
  tcp: TcpConfig
}

export interface PortView {
  id: string
  type: PortType
  portId: number | null
  comName: string | null
  bound: boolean
  state: string
  serial: SerialConfig
  tcp: TcpConfig
  comToTcpBytes: number
  tcpToComBytes: number
}

export interface TrafficEntry {
  seq: number
  direction: Direction
  ts: number
  length: number
  hex: string
  ascii: string
}

export interface DriverConfig {
  devicePath: string
  ioctlReadBufferBytes: number
  ioctlWriteChunkBytes: number
}

export interface HttpConfig {
  port: number
}

export interface AppConfigData {
  driver: DriverConfig
  http: HttpConfig
  ports: PortSpec[]
}

export interface Status {
  protocolVersion: number
  portCount: number
  virtualCount: number
  realCount: number
  ports: PortView[]
}
