use std::{
    io,
    net::{TcpListener, TcpStream, SocketAddr},
    thread,
    time::{Duration, Instant},
};

use tauri::{Manager, WebviewWindow};
use tauri_plugin_shell::{
    process::{CommandChild, CommandEvent},
    ShellExt,
};

struct BackendProcess {
    // Keep the sidecar process alive for the lifetime of the desktop app.
    _child: CommandChild,
}

fn reserve_loopback_port() -> io::Result<u16> {
    let listener = TcpListener::bind(("127.0.0.1", 0))?;
    Ok(listener.local_addr()?.port())
}

fn wait_for_backend(port: u16, timeout: Duration) -> io::Result<()> {
    let address = SocketAddr::from(([127, 0, 0, 1], port));
    let deadline = Instant::now() + timeout;

    loop {
        if TcpStream::connect_timeout(&address, Duration::from_millis(300)).is_ok() {
            return Ok(());
        }

        if Instant::now() >= deadline {
            return Err(io::Error::new(
                io::ErrorKind::TimedOut,
                "The GarageBand Web Studio local service did not become ready in time.",
            ));
        }

        thread::sleep(Duration::from_millis(200));
    }
}

fn navigate_to(window: &WebviewWindow, url: &str) -> Result<(), Box<dyn std::error::Error>> {
    window.navigate(tauri::Url::parse(url)?)?;
    Ok(())
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    tauri::Builder::default()
        .plugin(tauri_plugin_shell::init())
        .setup(|app| {
            let window = app
                .get_webview_window("main")
                .ok_or_else(|| io::Error::new(io::ErrorKind::NotFound, "Main window is missing"))?;

            // Development uses the Next.js server started by the Tauri CLI.
            if cfg!(debug_assertions) {
                navigate_to(&window, "http://127.0.0.1:3000")?;
            } else {
                // Pick a free loopback port so this app can coexist with the
                // current Electron version, which uses a fixed port.
                let port = reserve_loopback_port()?;
                let resource_dir = app.path().resource_dir()?;
                let launcher = resource_dir.join("launch-server.cjs");
                if !launcher.is_file() {
                    return Err(io::Error::new(
                        io::ErrorKind::NotFound,
                        format!("Bundled server launcher is missing: {}", launcher.display()),
                    )
                    .into());
                }

                let command = app
                    .shell()
                    .sidecar("node")?
                    .args([launcher.to_string_lossy().into_owned()])
                    .env("PORT", port.to_string())
                    .env("HOSTNAME", "127.0.0.1")
                    .env("NODE_ENV", "production")
                    .env("NEXT_TELEMETRY_DISABLED", "1")
                    .kill_on_drop(true);

                let (mut events, child) = command.spawn()?;
                app.manage(BackendProcess { _child: child });

                tauri::async_runtime::spawn(async move {
                    while let Some(event) = events.recv().await {
                        match event {
                            CommandEvent::Stdout(line) => {
                                println!("GarageBand service: {}", String::from_utf8_lossy(&line));
                            }
                            CommandEvent::Stderr(line) => {
                                eprintln!("GarageBand service: {}", String::from_utf8_lossy(&line));
                            }
                            CommandEvent::Error(error) => {
                                eprintln!("GarageBand service process error: {error}");
                            }
                            CommandEvent::Terminated(_) => {
                                eprintln!("GarageBand Web Studio local service stopped.");
                            }
                            _ => {}
                        }
                    }
                });

                wait_for_backend(port, Duration::from_secs(45))?;
                navigate_to(&window, &format!("http://127.0.0.1:{port}"))?;
            }

            Ok(())
        })
        .run(tauri::generate_context!())
        .expect("error while running GarageBand Web Studio");
}
