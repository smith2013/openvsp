package com.openvsp.bridge;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Bounded per-port traffic ring with SSE fan-out. Only {@link TcpBridge}
 * records entries (never the UI), so the driver ring is never contended.
 */
public final class TrafficLog {
    public static final String COM_TO_TCP = "COM_TO_TCP";
    public static final String TCP_TO_COM = "TCP_TO_COM";

    public record Entry(long seq, String direction, long ts, int length, String hex, String ascii) {
    }

    private static final int MAX_ENTRIES = 500;
    private static final int HEX_PER_ENTRY = 64;

    private final ArrayDeque<Entry> ring = new ArrayDeque<>();
    private final ConcurrentLinkedQueue<BlockingQueue<Entry>> subscribers = new ConcurrentLinkedQueue<>();
    private final AtomicLong sequence = new AtomicLong();
    private final AtomicLong comToTcpBytes = new AtomicLong();
    private final AtomicLong tcpToComBytes = new AtomicLong();

    public void record(String direction, byte[] data, int off, int len) {
        if (len <= 0)
            return;
        long seq = sequence.incrementAndGet();
        int n = Math.min(len, HEX_PER_ENTRY);
        Entry entry = new Entry(seq, direction, System.currentTimeMillis(), len,
                toHex(data, off, n), toAscii(data, off, n));
        synchronized (ring) {
            ring.addLast(entry);
            while (ring.size() > MAX_ENTRIES)
                ring.removeFirst();
        }
        if (COM_TO_TCP.equals(direction))
            comToTcpBytes.addAndGet(len);
        else
            tcpToComBytes.addAndGet(len);
        for (BlockingQueue<Entry> q : subscribers)
            q.offer(entry);
    }

    public List<Entry> since(long afterSeq) {
        List<Entry> result = new ArrayList<>();
        synchronized (ring) {
            for (Entry e : ring)
                if (e.seq() > afterSeq)
                    result.add(e);
        }
        return result;
    }

    public void subscribe(BlockingQueue<Entry> queue) {
        subscribers.add(queue);
    }

    public void unsubscribe(BlockingQueue<Entry> queue) {
        subscribers.remove(queue);
    }

    public long comToTcpBytes() {
        return comToTcpBytes.get();
    }

    public long tcpToComBytes() {
        return tcpToComBytes.get();
    }

    private static String toHex(byte[] data, int off, int len) {
        StringBuilder sb = new StringBuilder(len * 3);
        for (int i = 0; i < len; i++) {
            if (i > 0)
                sb.append(' ');
            sb.append(String.format("%02X", data[off + i] & 0xFF));
        }
        return sb.toString();
    }

    private static String toAscii(byte[] data, int off, int len) {
        StringBuilder sb = new StringBuilder(len);
        for (int i = 0; i < len; i++) {
            int b = data[off + i] & 0xFF;
            sb.append(b >= 32 && b < 127 ? (char) b : '.');
        }
        return sb.toString();
    }
}
