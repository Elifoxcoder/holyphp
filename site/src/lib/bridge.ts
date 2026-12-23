/* Cross-tab BroadcastChannel bridge between Learn/Reference and Playground IDE. */
import { appStore } from './appStore';

const CHANNEL_NAME = 'holyphp-playground-v1';

export interface TransferPayload {
  code: string;
  filename: string;
  title?: string;
  autoRun?: boolean;
}

class PlaygroundBridge {
  private ch: BroadcastChannel | null = null;
  private peerId = 'tab_' + Math.random().toString(36).slice(2, 10);
  private peers = new Map<string, { kind: 'learn' | 'playground'; accountId: string; ts: number }>();
  private resolvers = new Map<string, (msg: any) => void>();
  private listeners = new Set<() => void>();
  private onReceive: ((payload: TransferPayload) => void) | null = null;
  private isPlayground = false;

  private accountId() {
    const u = appStore.getSnapshot().user;
    return u ? String(u.id) : 'guest';
  }

  init(isPlayground: boolean) {
    if (typeof window === 'undefined' || typeof BroadcastChannel === 'undefined') return;
    this.isPlayground = isPlayground;
    if (this.ch) return;
    this.ch = new BroadcastChannel(CHANNEL_NAME);
    this.ch.onmessage = (ev) => this.handle(ev.data);
    this.announce();
    setInterval(() => this.prune(), 4000);
    window.addEventListener('beforeunload', () => {
      try { this.ch?.postMessage({ type: 'BYE', peerId: this.peerId }); } catch {}
    });
  }

  subscribe(fn: () => void) {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }

  private emit() { this.listeners.forEach((l) => l()); }

  announce() {
    try {
      this.ch?.postMessage({
        type: 'HELLO',
        peerId: this.peerId,
        kind: this.isPlayground ? 'playground' : 'learn',
        accountId: this.accountId(),
      });
    } catch {}
  }

  private prune() {
    const now = Date.now();
    let changed = false;
    for (const [k, v] of this.peers) {
      if (now - v.ts > 12000) { this.peers.delete(k); changed = true; }
    }
    if (changed) this.emit();
  }

  hasPeer(kind: 'learn' | 'playground'): boolean {
    const acc = this.accountId();
    for (const v of this.peers.values()) {
      if (v.kind === kind && v.accountId === acc) return true;
    }
    return false;
  }

  setReceiver(fn: (payload: TransferPayload) => void) {
    this.onReceive = fn;
  }

  private handle(msg: any) {
    if (!msg || typeof msg !== 'object' || msg.peerId === this.peerId) return;
    if (msg.type === 'BYE') {
      this.peers.delete(msg.peerId);
      this.emit();
      return;
    }
    if (msg.type === 'HELLO') {
      this.peers.set(msg.peerId, { kind: msg.kind, accountId: msg.accountId, ts: Date.now() });
      this.emit();
      this.ch?.postMessage({
        type: 'READY',
        peerId: this.peerId,
        kind: this.isPlayground ? 'playground' : 'learn',
        accountId: this.accountId(),
      });
      return;
    }
    if (msg.type === 'READY') {
      this.peers.set(msg.peerId, { kind: msg.kind, accountId: msg.accountId, ts: Date.now() });
      this.emit();
      if (msg.reqId && this.resolvers.has(msg.reqId)) {
        const res = this.resolvers.get(msg.reqId)!;
        this.resolvers.delete(msg.reqId);
        res(msg);
      }
      return;
    }
    if (msg.type === 'PING' && this.isPlayground && msg.accountId === this.accountId()) {
      this.peers.set(msg.peerId, { kind: 'learn', accountId: msg.accountId, ts: Date.now() });
      this.emit();
      this.ch?.postMessage({
        type: 'READY',
        peerId: this.peerId,
        reqId: msg.reqId,
        kind: 'playground',
        accountId: this.accountId(),
      });
      return;
    }
    if (msg.type === 'OPEN_EXAMPLE' && this.isPlayground && msg.accountId === this.accountId()) {
      this.onReceive?.({
        code: String(msg.code || ''),
        filename: String(msg.filename || 'example.hphp'),
        title: msg.title,
        autoRun: Boolean(msg.autoRun),
      });
      this.ch?.postMessage({ type: 'ACK', peerId: this.peerId, transferId: msg.transferId });
      return;
    }
    if (msg.type === 'ACK' && msg.transferId && this.resolvers.has('ack:' + msg.transferId)) {
      const res = this.resolvers.get('ack:' + msg.transferId)!;
      this.resolvers.delete('ack:' + msg.transferId);
      res(true);
    }
  }

  async sendToPlayground(payload: TransferPayload) {
    this.init(false);
    const accountId = this.accountId();
    const transferId = 'tr_' + Date.now().toString(36) + '_' + Math.random().toString(36).slice(2, 7);

    if (this.ch) {
      const reqId = 'ping_' + transferId;
      const peer = await new Promise<any>((resolve) => {
        const t = setTimeout(() => { this.resolvers.delete(reqId); resolve(null); }, 180);
        this.resolvers.set(reqId, (m) => { clearTimeout(t); resolve(m); });
        this.ch!.postMessage({ type: 'PING', peerId: this.peerId, reqId, accountId });
      });
      if (peer) {
        const acked = await new Promise<boolean>((resolve) => {
          const t = setTimeout(() => { this.resolvers.delete('ack:' + transferId); resolve(false); }, 350);
          this.resolvers.set('ack:' + transferId, () => { clearTimeout(t); resolve(true); });
          this.ch!.postMessage({ type: 'OPEN_EXAMPLE', peerId: this.peerId, transferId, accountId, ...payload });
        });
        if (acked) {
          appStore.toast('Sent to open Playground tab', payload.filename, 'mint');
          return;
        }
      }
    }

    try {
      localStorage.setItem(
        'hphp-transfer-' + transferId,
        JSON.stringify({ ...payload, expiresAt: Date.now() + 300_000 })
      );
    } catch {}
    window.open('/playground/?transfer=' + encodeURIComponent(transferId), '_blank', 'noopener');
    appStore.toast('Opened in Playground', payload.filename, 'info');
  }

  consumeTransferFromUrl(): TransferPayload | null {
    if (typeof window === 'undefined') return null;
    const id = new URLSearchParams(location.search).get('transfer');
    if (!id) return null;
    try {
      const raw = localStorage.getItem('hphp-transfer-' + id);
      localStorage.removeItem('hphp-transfer-' + id);
      const url = new URL(location.href);
      url.searchParams.delete('transfer');
      history.replaceState(null, '', url.pathname + url.search);
      if (!raw) return null;
      const parsed = JSON.parse(raw);
      if (!parsed?.code || (parsed.expiresAt && parsed.expiresAt < Date.now())) return null;
      return parsed;
    } catch {
      return null;
    }
  }
}

export const bridge = new PlaygroundBridge();
