/* net_fetch.h on Android: FfdActivity's NetFetch.java (HttpURLConnection) opens the request, C asks for its header and its bytes */
#ifdef __ANDROID__
#include "packsrc.h"
#if FFD_NET
#include "net_head.h"
#include "../runtime/runtime.h"
#include <SDL3/SDL.h>
#include <jni.h>
#include <pthread.h>
#include <stdio.h>

/* the requests under way: after a cancel the old one may still be ending while the next one runs. Each stands in the list with its own *stop, and
 * net_cancel ends exactly those whose *stop is set. An entry lives on its net_fetch's stack: it is taken out under the lock before that returns */
typedef struct req { jobject o; const volatile int *stop; struct req *next; } req_t;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static req_t *g_reqs;
static int bad(JNIEnv *e) { if (!(*e)->ExceptionCheck(e)) return 0; (*e)->ExceptionClear(e); return 1; }

int net_sys_fetch(const char *url, int64_t from, const char *if_range, const volatile int *stop, const net_sink_t *sink) {
    JNIEnv *e = (JNIEnv *)SDL_GetAndroidJNIEnv();
    int local = 0, rc = NET_NONE;
    if (!e) return NET_NONE;
#if FFD_TEST_HOOKS
    local = !strncmp(url, "http://127.0.0.1:", 17);  /* TEST: this device only, and never by way of a proxy (NetFetch.java) */
#endif
    if ((*e)->PushLocalFrame(e, 32)) { bad(e); return NET_NONE; }
    jobject act = (jobject)SDL_GetAndroidActivity(), o = NULL;
    jclass ac = act ? (*e)->GetObjectClass(e, act) : NULL, c = NULL;
    jmethodID m = ac ? (*e)->GetMethodID(e, ac, "netFetch", "()Lcom/ffdimensions/recomp/NetFetch;") : NULL;
    if (m && !bad(e)) o = (*e)->CallObjectMethod(e, act, m);
    if (bad(e) || !o) goto out;
    c = (*e)->GetObjectClass(e, o);
    jmethodID open = (*e)->GetMethodID(e, c, "open", "(Ljava/lang/String;JLjava/lang/String;Z)I");
    jmethodID field = open ? (*e)->GetMethodID(e, c, "field", "(Ljava/lang/String;)Ljava/lang/String;") : NULL;
    jmethodID status = field ? (*e)->GetMethodID(e, c, "status", "()I") : NULL;
    jmethodID read = status ? (*e)->GetMethodID(e, c, "read", "([B)I") : NULL;
    jmethodID why = read ? (*e)->GetMethodID(e, c, "why", "()I") : NULL;
    jmethodID close = why ? (*e)->GetMethodID(e, c, "close", "()V") : NULL;
    req_t me = {.stop = stop};
    if (bad(e) || !close || !(me.o = (*e)->NewGlobalRef(e, o))) goto out;
    pthread_mutex_lock(&g_lock); me.next = g_reqs; g_reqs = &me; pthread_mutex_unlock(&g_lock);
    if (*stop) { rc = NET_STOPPED; goto end; }
    rc = (*e)->CallIntMethod(e, o, open, (*e)->NewStringUTF(e, url), (jlong)from, from > 0 && if_range ? (*e)->NewStringUTF(e, if_range) : NULL, (jboolean)local);
    if (bad(e)) rc = NET_LOST;
    if (rc != NET_OK) goto end;
    {
        static const char *const names[] = {"Content-Length", "Location", "Content-Type", "Content-Range", "ETag", "Last-Modified"};
        net_head_t h = {.length = -1};
        h.status = (*e)->CallIntMethod(e, o, status);
        for (int i = 0; i < 6; i++) {
            jstring v = (jstring)(*e)->CallObjectMethod(e, o, field, (*e)->NewStringUTF(e, names[i]));
            const char *t = !bad(e) && v ? (*e)->GetStringUTFChars(e, v, NULL) : NULL;
            char l[2200];
            if (!t) continue;
            int n = snprintf(l, sizeof l, "%s: %s", names[i], t);
            if (n < (int)sizeof l) nh_line(&h, l, (size_t)n);  /* (longer: as not there) */
            (*e)->ReleaseStringUTFChars(e, v, t);
        }
        if (*stop || sink->head(sink->u, &h)) { rc = NET_STOPPED; goto end; }
    }
    jbyteArray a = (*e)->NewByteArray(e, 32768);
    if (bad(e) || !a) { rc = NET_LOST; goto end; }
    for (;;) {
        static _Thread_local jbyte buf[32768];
        if (*stop) { rc = NET_STOPPED; break; }
        int n = (*e)->CallIntMethod(e, o, read, a);
        if (bad(e)) { rc = NET_LOST; break; }
        if (n < 0) { rc = (*e)->CallIntMethod(e, o, why); break; }  /* the end, or why not */
        if (n > (int)sizeof buf) { rc = NET_LOST; break; }
        (*e)->GetByteArrayRegion(e, a, 0, n, buf);
        if (n && sink->data(sink->u, buf, (size_t)n)) { rc = NET_STOPPED; break; }
    }
end:
    (*e)->CallVoidMethod(e, o, close);
    bad(e);
    pthread_mutex_lock(&g_lock);
    for (req_t **p = &g_reqs; *p; p = &(*p)->next) if (*p == &me) { *p = me.next; break; }
    pthread_mutex_unlock(&g_lock);
    (*e)->DeleteGlobalRef(e, me.o);
out:
    bad(e);
    (*e)->PopLocalFrame(e, NULL);
    return *stop ? NET_STOPPED : rc;
}
void net_cancel(void) {
    JNIEnv *e = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (!e) return;
    pthread_mutex_lock(&g_lock);
    for (req_t *r = g_reqs; r; r = r->next) {
        if (!*r->stop) continue;
        jclass c = (*e)->GetObjectClass(e, r->o);
        jmethodID m = (*e)->GetMethodID(e, c, "cancel", "()V");  /* (starts a thread of its own and returns) */
        if (m) (*e)->CallVoidMethod(e, r->o, m);
        bad(e);
        (*e)->DeleteLocalRef(e, c);
    }
    pthread_mutex_unlock(&g_lock);
}
#endif
#endif
