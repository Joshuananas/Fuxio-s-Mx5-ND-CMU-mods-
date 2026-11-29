p = "/home/fuxio/aa-proxy-rs/build.rs"
s = open(p).read()
s = s.replace('.protoc_path("/usr/bin/protoc")',
              '.protoc_path(std::path::Path::new("/usr/bin/protoc"))')
open(p, "w").write(s)
import subprocess
print(subprocess.run(["sed", "-n", "50,56p", p], capture_output=True,
                     text=True).stdout)
