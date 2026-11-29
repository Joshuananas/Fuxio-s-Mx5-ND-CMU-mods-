p = "/home/fuxio/aa-proxy-rs/src/proxy.rs"
s = open(p).read()
old = """    let (stream, addr) = match timeout(TCP_CLIENT_TIMEOUT, retval)
        .await
        .map_err(|e| std::io::Error::other(e))
    {
        Ok(Ok((stream, addr))) => (stream, addr),
        Err(e) | Ok(Err(e)) => {
            error!("{} 📵 TCP server: {}, restarting...", NAME, e);
            return Err(Box::new(e));
        }
    };
"""
new = """    let (mut stream, mut addr) = match timeout(TCP_CLIENT_TIMEOUT, retval)
        .await
        .map_err(|e| std::io::Error::other(e))
    {
        Ok(Ok((stream, addr))) => (stream, addr),
        Err(e) | Ok(Err(e)) => {
            error!("{} 📵 TCP server: {}, restarting...", NAME, e);
            return Err(Box::new(e));
        }
    };
    // drain backlog: keep only the newest phone connection (older ones are stale)
    while let Ok(Ok((s, a))) = timeout(std::time::Duration::from_millis(30), listener.accept()).await {
        info!("{} dropping stale TCP client {:?}, using newer {:?}", NAME, addr, a);
        stream = s;
        addr = a;
    }
"""
if old not in s:
    raise SystemExit("pattern not found")
open(p, "w").write(s.replace(old, new, 1))
print("patched")
