package com.tabextend.transport;

import android.os.Build;
import android.util.Log;

import com.tabextend.ui.PerformanceStats;

import java.io.BufferedInputStream;
import java.io.DataInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * TCP server listening on port 27183 for ADB-forwarded or Wi-Fi connections.
 */
public final class TcpReceiverServer {
    private static final String TAG = "TabExtendNet";

    public interface Listener {
        void onWaiting(int port);
        void onConnected(String remoteAddress);
        void onVideoConfig(Protocol.VideoConfig config);
        void onVideoFrame(byte[] data, long timestampUs, boolean isKeyframe);
        void onDisconnected(String reason);
        void onError(String message);
    }

    private final int port;
    private final int screenWidth;
    private final int screenHeight;
    private final int densityDpi;
    private final int capabilities;
    private final PerformanceStats stats;
    private final Listener listener;

    private volatile boolean running = false;
    private ServerSocket serverSocket;
    private Socket clientSocket;
    private Thread serverThread;
    private long txSequence = 0;

    public TcpReceiverServer(int port, int screenWidth, int screenHeight, int densityDpi,
                             int capabilities, PerformanceStats stats, Listener listener) {
        this.port = port;
        this.screenWidth = screenWidth;
        this.screenHeight = screenHeight;
        this.densityDpi = densityDpi;
        this.capabilities = capabilities;
        this.stats = stats;
        this.listener = listener;
    }

    public void start() {
        if (running) return;
        running = true;
        serverThread = new Thread(new Runnable() {
            @Override
            public void run() {
                acceptLoop();
            }
        }, "TabExtend-NetServer");
        serverThread.start();
    }

    public void stop() {
        running = false;
        closeClient();
        if (serverSocket != null) {
            try { serverSocket.close(); } catch (IOException ignored) {}
            serverSocket = null;
        }
        if (serverThread != null) {
            serverThread.interrupt();
            serverThread = null;
        }
    }

    private void acceptLoop() {
        try {
            serverSocket = new ServerSocket();
            serverSocket.setReuseAddress(true);
            serverSocket.bind(new InetSocketAddress(port));
        } catch (IOException e) {
            if (listener != null) listener.onError("Cannot bind port " + port + ": " + e.getMessage());
            return;
        }

        while (running) {
            try {
                if (listener != null) listener.onWaiting(port);
                Socket sock = serverSocket.accept();
                sock.setTcpNoDelay(true);
                sock.setReceiveBufferSize(256 * 1024);
                clientSocket = sock;

                String remote = sock.getRemoteSocketAddress() != null
                        ? sock.getRemoteSocketAddress().toString() : "USB/ADB";
                if (listener != null) listener.onConnected(remote);

                handleClient(sock);
            } catch (IOException e) {
                if (running) {
                    Log.w(TAG, "Accept/client loop ended: " + e.getMessage());
                }
            } finally {
                closeClient();
                if (running && listener != null) {
                    listener.onDisconnected("Connection closed");
                }
            }
        }
    }

    private void handleClient(Socket sock) throws IOException {
        DataInputStream in = new DataInputStream(new BufferedInputStream(sock.getInputStream(), 65536));
        OutputStream out = sock.getOutputStream();

        byte[] hdrBuf = new byte[Protocol.HEADER_SIZE];
        Protocol.Header hdr = new Protocol.Header();

        while (running) {
            in.readFully(hdrBuf, 0, Protocol.HEADER_SIZE);
            if (!Protocol.decodeHeader(hdrBuf, hdr)) {
                throw new IOException("Invalid protocol header magic/version/length");
            }

            byte[] payload = new byte[hdr.payloadLength];
            if (hdr.payloadLength > 0) {
                in.readFully(payload, 0, hdr.payloadLength);
            }
            stats.recordBytes(Protocol.HEADER_SIZE + hdr.payloadLength);

            switch (hdr.type) {
                case Protocol.MSG_HELLO:
                    sendHelloAck(out);
                    break;
                case Protocol.MSG_VIDEO_CONFIG:
                    Protocol.VideoConfig cfg = Protocol.decodeVideoConfig(payload);
                    if (cfg != null && listener != null) {
                        listener.onVideoConfig(cfg);
                    }
                    break;
                case Protocol.MSG_VIDEO_FRAME:
                    boolean isKey = (hdr.flags & Protocol.FLAG_KEYFRAME) != 0;
                    if (listener != null) {
                        listener.onVideoFrame(payload, hdr.timestampUs, isKey);
                    }
                    break;
                case Protocol.MSG_PING:
                    if (payload.length >= 8) {
                        sendPong(out, payload);
                    }
                    break;
                case Protocol.MSG_DISCONNECT:
                    return;
                case Protocol.MSG_ERROR:
                    if (listener != null) {
                        listener.onError("Host error received");
                    }
                    return;
                default:
                    break;
            }
        }
    }

    private synchronized void sendHelloAck(OutputStream out) throws IOException {
        ByteBuffer ack = ByteBuffer.allocate(12).order(ByteOrder.BIG_ENDIAN);
        ack.put((byte) 1); // accepted
        ack.put(Protocol.VERSION);
        ack.putInt(capabilities);
        ack.putShort((short) screenWidth);
        ack.putShort((short) screenHeight);
        ack.put((byte) 30); // preferredFps
        ack.put((byte) 0);
        byte[] payload = ack.array();

        byte[] hdr = new byte[Protocol.HEADER_SIZE];
        long nowUs = System.nanoTime() / 1000L;
        Protocol.encodeHeader(Protocol.MSG_HELLO_ACK, Protocol.FLAG_NONE, ++txSequence, nowUs, payload.length, hdr);
        out.write(hdr);
        out.write(payload);

        // Also send our HELLO with device name & real metrics
        byte[] helloPayload = Protocol.encodeHello(capabilities, screenWidth, screenHeight, densityDpi, 30,
                Build.MANUFACTURER + " " + Build.MODEL);
        Protocol.encodeHeader(Protocol.MSG_HELLO, Protocol.FLAG_NONE, ++txSequence, nowUs, helloPayload.length, hdr);
        out.write(hdr);
        out.write(helloPayload);
        out.flush();
    }

    private synchronized void sendPong(OutputStream out, byte[] pingPayload) throws IOException {
        ByteBuffer pong = ByteBuffer.allocate(16).order(ByteOrder.BIG_ENDIAN);
        pong.put(pingPayload, 0, 8);
        long nowUs = System.nanoTime() / 1000L;
        pong.putLong(nowUs);
        byte[] payload = pong.array();

        byte[] hdr = new byte[Protocol.HEADER_SIZE];
        Protocol.encodeHeader(Protocol.MSG_PONG, Protocol.FLAG_NONE, ++txSequence, nowUs, payload.length, hdr);
        out.write(hdr);
        out.write(payload);
        out.flush();
    }

    private void closeClient() {
        if (clientSocket != null) {
            try { clientSocket.close(); } catch (IOException ignored) {}
            clientSocket = null;
        }
    }
}
