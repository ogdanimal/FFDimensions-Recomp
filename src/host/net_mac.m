/* net_fetch.h with NSURLSession (macOS). One copy: the 1.1.3 engine object leaves net_sys_fetch undefined and binds to this one, as mac_pick.m */
#include "packsrc.h"
#if FFD_NET
#import <Foundation/Foundation.h>
#include "net_head.h"
#include "../runtime/runtime.h"
#include <stdio.h>

@interface FFDNetFetch : NSObject <NSURLSessionDataDelegate> {
@public
    const net_sink_t *sink;
    const volatile int *stop;
    int64_t want, got;
    int ended, login, rc;
    dispatch_semaphore_t done;
}
@end
@implementation FFDNetFetch
/* never followed: packdl.c checks each address; the answer itself comes as the response */
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t willPerformHTTPRedirection:(NSHTTPURLResponse *)r newRequest:(NSURLRequest *)q
    completionHandler:(void (^)(NSURLRequest *))go { go(nil); }
/* the server's certificate: the system's own check. A name and password, a client certificate: never */
- (void)challenge:(NSURLAuthenticationChallenge *)c go:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))go {
    if ([c.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust]) { go(NSURLSessionAuthChallengePerformDefaultHandling, nil); return; }
    login = 1;
    go(NSURLSessionAuthChallengeCancelAuthenticationChallenge, nil);
}
- (void)URLSession:(NSURLSession *)s didReceiveChallenge:(NSURLAuthenticationChallenge *)c completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))go { [self challenge:c go:go]; }
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didReceiveChallenge:(NSURLAuthenticationChallenge *)c
    completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))go { [self challenge:c go:go]; }
- (void)URLSession:(NSURLSession *)s dataTask:(NSURLSessionDataTask *)t didReceiveResponse:(NSURLResponse *)resp completionHandler:(void (^)(NSURLSessionResponseDisposition))go {
    net_head_t h = {.length = -1};
    static const char *const names[] = {"Content-Length", "Location", "Content-Type", "Content-Range", "ETag", "Last-Modified"};
    if ([resp isKindOfClass:[NSHTTPURLResponse class]]) {
        NSHTTPURLResponse *r = (NSHTTPURLResponse *)resp;
        h.status = (int)r.statusCode;
        for (int i = 0; i < 6; i++) {
            NSString *n = @(names[i]), *v = nil;
            for (NSString *k in r.allHeaderFields) if ([k caseInsensitiveCompare:n] == NSOrderedSame) v = r.allHeaderFields[k];
            const char *l = v ? [NSString stringWithFormat:@"%@: %@", n, v].UTF8String : NULL;
            if (l) nh_line(&h, l, strlen(l));
        }
    }
    want = h.length;
    if (*stop || sink->head(sink->u, &h)) { ended = 1; go(NSURLSessionResponseCancel); return; }
    go(NSURLSessionResponseAllow);
}
- (void)URLSession:(NSURLSession *)s dataTask:(NSURLSessionDataTask *)t didReceiveData:(NSData *)d {
    if (ended) return;
    __block int bad = 0;
    [d enumerateByteRangesUsingBlock:^(const void *p, NSRange r, BOOL *end) {
        self->got += (int64_t)r.length;
        if (*self->stop || self->sink->data(self->sink->u, p, r.length)) bad = *end = 1;
    }];
    if (bad) { ended = 1; [t cancel]; }
}
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didCompleteWithError:(NSError *)e {
    if (e && !ended && !*stop) rt_log("download: NSURLSession's answer %ld\n", (long)e.code);
    if (ended || *stop) rc = NET_STOPPED;
    else if (login) rc = NET_LOGIN;
    else if (!e) rc = want >= 0 && got < want && got ? NET_LOST : NET_OK;
    else switch (e.code) {
    case NSURLErrorNotConnectedToInternet: case NSURLErrorCannotFindHost: case NSURLErrorDNSLookupFailed: case NSURLErrorCannotConnectToHost:
    case NSURLErrorInternationalRoamingOff: case NSURLErrorDataNotAllowed: case NSURLErrorCallIsActive: rc = NET_OFFLINE; break;
    case NSURLErrorTimedOut: rc = NET_TIMEOUT; break;
    case NSURLErrorSecureConnectionFailed: case NSURLErrorServerCertificateHasBadDate: case NSURLErrorServerCertificateUntrusted:
    case NSURLErrorServerCertificateHasUnknownRoot: case NSURLErrorServerCertificateNotYetValid: case NSURLErrorClientCertificateRejected:
    case NSURLErrorClientCertificateRequired: case NSURLErrorAppTransportSecurityRequiresSecureConnection: rc = NET_CERTIFICATE; break;
    case NSURLErrorUserAuthenticationRequired: case NSURLErrorUserCancelledAuthentication: rc = NET_LOGIN; break;
    default: rc = NET_LOST;
    }
    dispatch_semaphore_signal(done);
}
@end

int net_sys_fetch(const char *url, int64_t from, const char *if_range, const volatile int *stop, const net_sink_t *sink) {
    const int local = FFD_TEST_HOOKS && !strncmp(url, "http://127.0.0.1:", 17);  /* TEST: this machine only, and never by way of a proxy: that could be another one */
    if (!local && strncmp(url, "https://", 8)) return NET_LOST;
    @autoreleasepool {
        NSURL *u = [NSURL URLWithString:@(url)];
        if (!u) return NET_LOST;
        NSURLSessionConfiguration *c = [NSURLSessionConfiguration ephemeralSessionConfiguration];  /* nothing is stored; nothing of the system's is used */
        c.HTTPCookieStorage = nil; c.HTTPShouldSetCookies = NO; c.HTTPCookieAcceptPolicy = NSHTTPCookieAcceptPolicyNever;
        c.URLCache = nil; c.URLCredentialStorage = nil; c.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        c.TLSMinimumSupportedProtocolVersion = tls_protocol_version_TLSv12;
        c.timeoutIntervalForRequest = 30;  /* without an answer or data; the system has no limit of its own for connecting */
        c.waitsForConnectivity = NO;
        if (local) c.connectionProxyDictionary = @{};
        NSMutableURLRequest *q = [NSMutableURLRequest requestWithURL:u];
        [q setValue:@"FFDimensions" forHTTPHeaderField:@"User-Agent"];
        [q setValue:@"en" forHTTPHeaderField:@"Accept-Language"];  /* (else the system's languages are sent) */
        [q setValue:@"identity" forHTTPHeaderField:@"Accept-Encoding"];
        if (from > 0 && if_range) {
            [q setValue:[NSString stringWithFormat:@"bytes=%lld-", (long long)from] forHTTPHeaderField:@"Range"];
            [q setValue:@(if_range) forHTTPHeaderField:@"If-Range"];
        }
        FFDNetFetch *d = [FFDNetFetch new];
        d->sink = sink; d->stop = stop; d->want = -1; d->rc = NET_LOST; d->done = dispatch_semaphore_create(0);
        NSURLSession *s = [NSURLSession sessionWithConfiguration:c delegate:d delegateQueue:nil];  /* nil: a serial queue */
        NSURLSessionDataTask *t = [s dataTaskWithRequest:q];
        [t resume];
        for (int told = 0; dispatch_semaphore_wait(d->done, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)); )
            if (*stop && !told) { told = 1; [t cancel]; }  /* (its end is waited for: the delegate uses the caller's memory) */
        [s finishTasksAndInvalidate];
        return d->rc;
    }
}
void net_cancel(void) {}  /* each request above sees its own *stop within 0.1 s; nothing is shared between two of them */
#endif
