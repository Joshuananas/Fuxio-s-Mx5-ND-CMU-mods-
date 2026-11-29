#!/bin/sh
sed -i '53d' /home/fuxio/aa-proxy-rs/build.rs
sed -i '52a\        .protoc_path("/usr/bin/protoc")' /home/fuxio/aa-proxy-rs/build.rs
sed -n '50,56p' /home/fuxio/aa-proxy-rs/build.rs
