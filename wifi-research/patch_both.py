old = b'env_value="/data_persist/oem-aa-mod/libpatch-blmjciaapa.so"'
new = (b'env_value="/data_persist/oem-aa-mod/libpatch-blmjciaapa.so:'
       b'/data_persist/oem-aa-mod/libpatch-aawifi.so"')
for name in ('sm.conf', 'sm_WCP.conf'):
    src = open(name, 'rb').read()
    assert src.count(old) == 1, (name, src.count(old))
    open(name, 'wb').write(src.replace(old, new, 1))
    print(name, 'patched stock:aawifi')
