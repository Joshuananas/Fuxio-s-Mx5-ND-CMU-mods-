p = '/home/fuxio/aa-proxy-rs/src/main.rs'
s = open(p).read()

# 1) After 15 failed bluetooth init attempts, give up and continue with
#    bluetooth=None (headless/no-adapter mode).
old1 = '''                Err(e) => {
                    bt_init_attempt += 1;
                    // Right after boot this is usually a race with bluetoothd
                    // (hci0 not exposed on the system bus yet), so log it as a
                    // warning and only escalate if the adapter stays missing.
                    if bt_init_attempt <= 10 {
                        warn!(
                            "{} Bluetooth adapter not ready yet (attempt {}): {}; retrying",
                            NAME, bt_init_attempt, e
                        );
                    } else {
                        error!(
                            "{} Bluetooth setup still failing (attempt {}): {}; retrying",
                            NAME, bt_init_attempt, e
                        );
                    }
                    tokio::time::sleep(std::time::Duration::from_secs(1)).await;
                    continue;
                }'''
new1 = '''                Err(e) => {
                    bt_init_attempt += 1;
                    if bt_init_attempt <= 10 {
                        warn!(
                            "{} Bluetooth adapter not ready yet (attempt {}): {}; retrying",
                            NAME, bt_init_attempt, e
                        );
                    } else if bt_init_attempt <= 15 {
                        error!(
                            "{} Bluetooth setup still failing (attempt {}): {}; retrying",
                            NAME, bt_init_attempt, e
                        );
                    } else {
                        error!(
                            "{} Bluetooth unavailable after {} attempts; continuing without adapter (no-BT/direct TCP mode)",
                            NAME, bt_init_attempt
                        );
                        break;
                    }
                    tokio::time::sleep(std::time::Duration::from_secs(1)).await;
                    continue;
                }'''
assert old1 in s, 'pattern1 not found'
s = s.replace(old1, new1, 1)

# 2) When bluetooth is None, skip the handshake and arm the phone TCP
#    listener directly (external WPP bootstrap does the rest).
old2 = '''                } else {
                    warn!(
                        "{} Bluetooth AA handshake requested but Bluetooth was not initialized; restart after clearing aa_server_tcp_addr",
                        NAME
                    );
                    tokio::time::sleep(std::time::Duration::from_secs(1)).await;
                    continue;
                }'''
new2 = '''                } else {
                    info!(
                        "{} No Bluetooth adapter: skipping AA handshake, waiting for phone TCP directly (external WPP bootstrap)",
                        NAME
                    );
                    tcp_start.notify_one();
                }'''
assert old2 in s, 'pattern2 not found'
s = s.replace(old2, new2, 1)

open(p, 'w').write(s)
print('patched')
