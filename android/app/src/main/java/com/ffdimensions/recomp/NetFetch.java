package com.ffdimensions.recomp;

import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/**
 * One HTTPS request for src/host/net_android.c (net_fetch.h; docs/orch/DOWNLOAD.md section 8), called on the download's own thread. It only
 * fetches: no redirect, no cookie, no login, no certificate rule of its own (the system's check stays as it is). The address comes from C.
 */
public final class NetFetch {
    /* net_fetch.h */
    private static final int OK = 0, STOPPED = 1, OFFLINE = 2, TIMEOUT = 3, CERTIFICATE = 4, LOGIN = 5, LOST = 6;
    /* the app is being closed (swiped away): Android may keep its process for a while, and the download must not go on there */
    private static final java.util.Set<NetFetch> live = java.util.concurrent.ConcurrentHashMap.newKeySet();
    private static volatile boolean closed;
    static void appOpen() { closed = false; }
    static void appClosed() {
        closed = true;
        for (NetFetch n : live) n.cancel();
    }

    private volatile HttpURLConnection c;
    private volatile boolean stopped;
    private boolean asked;  /* the request is out, its answer is being read */
    private InputStream in;
    private int status, why = OK;

    public int open(String url, long from, String ifRange, boolean local) {
        live.add(this);  /* (before the look at closed: one of the two always sees the other) */
        if (closed) return STOPPED;
        try {
            HttpURLConnection h = (HttpURLConnection)(local ? new URL(url).openConnection(java.net.Proxy.NO_PROXY) : new URL(url).openConnection());
            if (!(h instanceof javax.net.ssl.HttpsURLConnection) && !local) return LOST;  /* local: a test build and this device only */
            c = h;
            if (stopped) return STOPPED;
            h.setInstanceFollowRedirects(false);  /* packdl.c checks each address */
            h.setUseCaches(false);
            h.setConnectTimeout(15000);
            h.setReadTimeout(30000);
            h.setRequestProperty("User-Agent", "FFDimensions");
            h.setRequestProperty("Accept-Encoding", "identity");
            h.setRequestProperty("Connection", "close");  /* no kept connection, so no silent second try on one that has gone */
            if (from > 0 && ifRange != null) {
                h.setRequestProperty("Range", "bytes=" + from + "-");
                h.setRequestProperty("If-Range", ifRange);
            }
            asked = true;
            status = h.getResponseCode();
            asked = false;
            if (status < 100) return LOST;
            in = status >= 400 ? h.getErrorStream() : h.getInputStream();
            return OK;
        } catch (IOException | RuntimeException e) {
            return reason(e, false);
        }
    }
    public int status() { return status; }
    public String field(String name) { return c == null ? null : c.getHeaderField(name); }
    /** Bytes read, or -1: the end (why() = OK) or a fault (why() = the reason). */
    public int read(byte[] b) {
        try {
            return in == null ? -1 : in.read(b);
        } catch (IOException | RuntimeException e) {
            why = reason(e, true);
            return -1;
        }
    }
    public int why() { return why; }
    public void close() {
        live.remove(this);
        try { if (in != null) in.close(); } catch (IOException | RuntimeException e) { /* it is over */ }
        if (c != null) c.disconnect();
    }
    /** From the game's main thread: Android allows no network call there, and closing a secure connection is one. */
    public void cancel() {
        stopped = true;
        final HttpURLConnection h = c;
        if (h != null) new Thread(new Runnable() { public void run() { try { h.disconnect(); } catch (RuntimeException e) { /* it is over */ } } }, "net-cancel").start();
    }

    /** By the exception's type. Only a proxy's 407 has none of its own: Android turns it into a plain IOException or ProtocolException (the
     *  number is in its text), or, when no proxy is set, stumbles over the missing one while it reads the answer. */
    private int reason(Exception e, boolean reading) {
        if (stopped) return STOPPED;
        android.util.Log.i("ffd", "download: Android's answer " + e.getClass().getSimpleName());
        for (Throwable t = e; t != null; t = t.getCause())
            if (t instanceof java.security.cert.CertificateException || t instanceof java.security.cert.CertPathValidatorException) return CERTIFICATE;
        if (e instanceof java.net.SocketTimeoutException) return TIMEOUT;
        if (reading) return LOST;
        if (e instanceof javax.net.ssl.SSLHandshakeException || e instanceof javax.net.ssl.SSLPeerUnverifiedException
            || e instanceof javax.net.ssl.SSLProtocolException) return CERTIFICATE;
        if (e instanceof java.net.UnknownHostException || e instanceof java.net.ConnectException || e instanceof java.net.NoRouteToHostException) return OFFLINE;
        if (asked && e instanceof NullPointerException) return LOGIN;
        if ((e instanceof java.net.ProtocolException || e.getClass() == IOException.class) && String.valueOf(e.getMessage()).matches(".*\\b407\\b.*")) return LOGIN;
        return LOST;
    }
}
