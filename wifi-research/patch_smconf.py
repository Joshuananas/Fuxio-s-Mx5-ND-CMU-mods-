src = open('sm.conf', 'rb').read()
old = b'env_value="/data_persist/oem-aa-mod/libpatch-blmjciaapa.so"'
new = b'env_value="/data_persist/oem-aa-mod/libpatch-aawifi.so"'
assert src.count(old) == 1, src.count(old)
open('sm.conf', 'wb').write(src.replace(old, new, 1))
print('patched')
