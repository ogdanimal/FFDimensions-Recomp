"""dl-server.py FILE PORTFILE [CERT KEY]: a server on 127.0.0.1 for the pixel art download's tests (docs/orch/DOWNLOAD.md section 11).
/ok /redirect /loop /evil /cut (ends early once, then Range) /cutall /stop (nothing more after 30 %) /slow /page /404 /503 /401 /407 /empty (closes without an answer)
/long /short /changed. As a proxy (CONNECT) it asks for a name and password: 407"""
import http.server,socketserver,ssl,sys,time,threading
F=open(sys.argv[1],'rb').read(); seen={}
class H(http.server.BaseHTTPRequestHandler):
    protocol_version='HTTP/1.1'
    def log_message(self,*a): print(self.command,self.path,'range',self.headers.get('Range'),'if-range',self.headers.get('If-Range'),'agent',self.headers.get('User-Agent'),'| other headers:',sorted(k for k in self.headers.keys() if k not in('Host','Range','If-Range','User-Agent')),flush=True)
    def head(self,st,n=None,**k):
        self.send_response_only(st)
        for a,b in k.items(): self.send_header(a.replace('_','-'),b)
        if n is not None: self.send_header('Content-Length',str(n))
        self.end_headers()
    def body(self,b,wait=0,cut=None):
        for i in range(0,len(b),65536):
            if cut is not None and i>=cut: self.wfile.flush(); self.close_connection=True; self.connection.close(); return
            self.wfile.write(b[i:i+65536]); 
            if wait: time.sleep(wait)
    def do_GET(self):
        self.log_message(); p=self.path.split('?')[0]; n=seen[p]=seen.get(p,0)+1; base=f'{"https" if TLS else "http"}://127.0.0.1:{PORT}'; e='"v1"'; r=self.headers.get('Range')
        try:
            if p=='/redirect': return self.head(303,0,Location=base+'/ok')
            if p=='/loop': return self.head(302,0,Location=base+'/loop')
            if p=='/evil': return self.head(302,0,Location='http://localhost:1/x')
            if p=='/empty': self.close_connection=True; return
            if p=='/407': return self.head(407,0,Proxy_Authenticate='Basic realm="x"')
            if p in('/404','/503','/401','/403'): return self.head(int(p[1:]),0,**({'WWW_Authenticate':'Basic realm="x"'} if p=='/401' else {}))
            if p=='/page': self.head(200,18,Content_Type='text/html; charset=utf-8'); return self.wfile.write(b'<html>quota</html>')
            if p=='/long': self.head(200,None,ETag=e,Connection='close'); self.body(F+b'x'*70000); self.close_connection=True; return
            if p=='/short': self.head(200,len(F)-5,ETag=e); return self.body(F[:-5])
            if p=='/changed': g=bytearray(F); g[-9]^=1; self.head(200,len(F),ETag=e); return self.body(bytes(g))
            at=0
            if r and self.headers.get('If-Range')==e: at=int(r[6:-1]); self.head(206,len(F)-at,ETag=e,Content_Range=f'bytes {at}-{len(F)-1}/{len(F)}')
            else: self.head(200,len(F),ETag=e,Set_Cookie='a=b')
            if p=='/cut' and n<3: return self.body(F[at:],cut=len(F)//3)
            if p=='/cutall': return self.body(F[at:],cut=65536)
            if p=='/stop': self.wfile.write(F[:len(F)*3//10]); self.wfile.flush(); time.sleep(90); return
            self.body(F[at:],wait=.05 if p=='/slow' else 0)
        except (BrokenPipeError,ConnectionResetError,OSError): self.close_connection=True
    def do_CONNECT(self): self.log_message(); self.close_connection=True; self.head(407,0,Proxy_Authenticate='Basic realm="x"',Connection='close')
class S(socketserver.ThreadingMixIn,http.server.HTTPServer): daemon_threads=True
s=S(('127.0.0.1',0),H); PORT=s.server_address[1]; TLS=len(sys.argv)>4
if TLS: c=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(sys.argv[3],sys.argv[4]); s.socket=c.wrap_socket(s.socket,server_side=True)
open(sys.argv[2],'w').write(str(PORT)); s.serve_forever()
