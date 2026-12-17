//! Only the explicit snipping UI can start a recording. No general screen
//! capture service is exported and ffmpeg sees only the selected RGBA pixels.
use smithay::reexports::rustix::{
    event::{poll, PollFd, PollFlags, Timespec},
    fs::{fcntl_getfl, fcntl_setfl, OFlags},
};
use std::{
    env, fmt, fs,
    io::{self, Write},
    os::unix::fs::OpenOptionsExt,
    path::Path,
    process::{ChildStdin, Command, Stdio},
    sync::{
        mpsc::{self, Receiver, RecvTimeoutError, SyncSender, TryRecvError},
        Arc, Mutex,
    },
    thread,
    time::{Duration, Instant, SystemTime, UNIX_EPOCH},
};

const FPS: u32 = 20;
const TICK: Duration = Duration::from_millis(1000 / FPS as u64);
type Latest = Arc<Mutex<Option<(Instant, Vec<u8>)>>>;

pub struct Recording {
    latest: Latest,
    bytes: usize,
    stop: Option<SyncSender<Instant>>,
    finished: Receiver<bool>,
}

impl fmt::Debug for Recording {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("Recording")
            .field("stopping", &self.stop.is_none())
            .finish_non_exhaustive()
    }
}

impl Recording {
    pub fn start(width: u32, height: u32) -> io::Result<Self> {
        let home = env::var_os("HOME")
            .filter(|path| Path::new(path).is_absolute())
            .ok_or_else(|| io::Error::other("Missing home directory"))?;
        Self::start_in(&Path::new(&home).join("Videos/Recordings"), width, height)
    }

    fn start_in(dir: &Path, width: u32, height: u32) -> io::Result<Self> {
        let pixels = u64::from(width) * u64::from(height);
        if width < 2 || height < 2 || pixels > 40_000_000 {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "Invalid video dimensions",
            ));
        }
        let (stop, stopped) = mpsc::sync_channel(1);
        let (done, finished) = mpsc::channel();
        let feed = Feed {
            latest: Arc::default(),
            started: Instant::now(),
            stopped,
        };
        let recording = Self {
            latest: feed.latest.clone(),
            bytes: pixels as usize * 4,
            stop: Some(stop),
            finished,
        };
        let dir = dir.to_owned();
        thread::Builder::new()
            .name("luma-recorder".into())
            .spawn(move || {
                let result = feed.encode(&dir, width, height);
                if let Err(error) = &result {
                    tracing::warn!("Recording failed: {error}");
                }
                let _ = done.send(result.is_ok());
            })?;
        Ok(recording)
    }

    // Never wait for either a free slot or the encoder on the compositor thread.
    pub fn frame(&self, rgba: Vec<u8>) {
        if self.stop.is_some() && rgba.len() == self.bytes {
            if let Ok(mut latest) = self.latest.try_lock() {
                *latest = Some((Instant::now(), rgba));
            }
        }
    }

    pub fn stop(&mut self) {
        if let Some(stop) = self.stop.take() {
            let _ = stop.try_send(Instant::now());
        }
    }

    pub fn poll(&mut self) -> Option<bool> {
        match self.finished.try_recv() {
            Ok(saved) => Some(saved),
            Err(TryRecvError::Empty) => None,
            Err(TryRecvError::Disconnected) => Some(false),
        }
    }
}

impl Drop for Recording {
    fn drop(&mut self) {
        self.stop();
    }
}

struct Feed {
    latest: Latest,
    started: Instant,
    stopped: Receiver<Instant>,
}

impl Feed {
    fn encode(&self, dir: &Path, width: u32, height: u32) -> io::Result<()> {
        fs::create_dir_all(dir)?;
        let timestamp = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map_err(io::Error::other)?;
        let path = dir.join(format!("Recording-{}.mp4", timestamp.as_millis()));
        let file = fs::OpenOptions::new()
            .write(true)
            .create_new(true)
            .mode(0o600)
            .open(&path)?;
        let result = self.run(file, width, height);
        if result.is_err() {
            let _ = fs::remove_file(&path);
        }
        result
    }

    fn run(&self, file: fs::File, width: u32, height: u32) -> io::Result<()> {
        // A private, exclusively created descriptor prevents filename races.
        // Fragmented MP4 works on a pipe and keeps completed fragments readable
        // if a session ends abruptly. Pad odd selections with black, never by
        // sampling another row/column outside the user's chosen rectangle.
        let mut child = Command::new("ffmpeg")
            .args(["-nostdin", "-hide_banner", "-loglevel", "error", "-xerror"])
            .args(["-f", "rawvideo", "-pixel_format", "rgba", "-video_size"])
            .arg(format!("{width}x{height}"))
            .arg("-framerate")
            .arg(FPS.to_string())
            .args(["-i", "pipe:0", "-an", "-filter_threads", "2"])
            .args([
                "-vf",
                "pad=ceil(iw/2)*2:ceil(ih/2)*2:0:0:black,format=yuv420p",
            ])
            .args(["-c:v", "libx264", "-threads", "4", "-preset", "ultrafast"])
            .args(["-tune", "zerolatency", "-crf", "19", "-g", "40"])
            .args(["-movflags", "+frag_keyframe+empty_moov+default_base_moof"])
            .args(["-f", "mp4", "pipe:1"])
            .stdin(Stdio::piped())
            .stdout(file)
            .spawn()?;
        let result = (|| {
            let mut pipe = child
                .stdin
                .take()
                .ok_or_else(|| io::Error::other("No encoder pipe"))?;
            fcntl_setfl(&pipe, fcntl_getfl(&pipe)? | OFlags::NONBLOCK)?;
            self.stream(|frame| write_frame(&mut pipe, frame))?;
            drop(pipe);
            let deadline = Instant::now() + Duration::from_secs(15);
            while Instant::now() < deadline {
                if let Some(status) = child.try_wait()? {
                    if status.success() {
                        return Ok(());
                    }
                    return Err(io::Error::other(format!("ffmpeg exited with {status}")));
                }
                thread::sleep(Duration::from_millis(20));
            }
            Err(io::Error::new(
                io::ErrorKind::TimedOut,
                "Encoder did not finish",
            ))
        })();
        if result.is_err() {
            let _ = child.kill();
            let _ = child.wait();
        }
        result
    }

    // Time is measured from the user's Start until Stop, including codec startup
    // and stalls. Rawvideo carries no timestamps, so fill missed ticks using the
    // previous frame. Never show a future sample to fill a backlog.
    fn stream(&self, mut write: impl FnMut(&[u8]) -> io::Result<()>) -> io::Result<()> {
        let mut next = self.started;
        let mut current = None;
        let mut end = None;
        loop {
            if end.is_none() {
                let wait = if current.is_none() {
                    Duration::ZERO
                } else {
                    next.saturating_duration_since(Instant::now())
                };
                match self.stopped.recv_timeout(wait) {
                    Ok(at) => end = Some(at),
                    Err(RecvTimeoutError::Disconnected) => end = Some(Instant::now()),
                    Err(RecvTimeoutError::Timeout) => (),
                }
            }
            if end.is_some_and(|at| next >= at) && current.is_some() {
                return Ok(());
            }
            let incoming = {
                let mut latest = self.latest.lock().unwrap();
                latest.take_if(|(at, _)| current.is_none() || *at <= next)
            };
            if let Some((_, pixels)) = incoming {
                current = Some(pixels);
            }
            if let Some(pixels) = &current {
                write(pixels)?;
                next += TICK;
            } else if end.is_some() || self.started.elapsed() >= Duration::from_secs(4) {
                return Err(io::Error::other("No video frame received"));
            } else {
                thread::sleep(Duration::from_millis(5));
            }
        }
    }
}

fn write_frame(pipe: &mut ChildStdin, mut bytes: &[u8]) -> io::Result<()> {
    let deadline = Instant::now() + Duration::from_secs(10);
    while !bytes.is_empty() {
        match pipe.write(bytes) {
            Ok(0) => return Err(io::ErrorKind::WriteZero.into()),
            Ok(n) => bytes = &bytes[n..],
            Err(e) if e.kind() == io::ErrorKind::Interrupted => (),
            Err(e) if e.kind() == io::ErrorKind::WouldBlock => {
                let timeout = Timespec {
                    tv_sec: 1,
                    tv_nsec: 0,
                };
                let mut fds = [PollFd::new(&*pipe, PollFlags::OUT)];
                poll(&mut fds, Some(&timeout))?;
                if Instant::now() >= deadline {
                    return Err(io::Error::new(io::ErrorKind::TimedOut, "Encoder stalled"));
                }
            }
            Err(e) => return Err(e),
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fixture(duration_ms: u64) -> Feed {
        let (stop, stopped) = mpsc::sync_channel(1);
        let started = Instant::now();
        stop.send(started + Duration::from_millis(duration_ms))
            .unwrap();
        Feed {
            latest: Arc::default(),
            started,
            stopped,
        }
    }

    #[test]
    fn stalled_encoder_preserves_ticks_and_does_not_apply_updates_retroactively() {
        let feed = fixture(150);
        *feed.latest.lock().unwrap() = Some((feed.started, vec![1]));
        let mut result = Vec::new();
        feed.stream(|frame| {
            result.push(frame[0]);
            if result.len() == 1 {
                let later = feed.started + Duration::from_millis(80);
                *feed.latest.lock().unwrap() = Some((later, vec![2]));
            }
            Ok(())
        })
        .unwrap();
        assert_eq!(result, [1, 1, 2]);
    }

    #[test]
    fn invalid_dimensions_and_no_frames_fail() {
        for (w, h) in [(1, 2), (2, 0), (10_000, 5_000), (u32::MAX, u32::MAX)] {
            assert!(Recording::start_in(Path::new("/"), w, h).is_err());
        }
        assert!(fixture(10).stream(|_| panic!("unexpected frame")).is_err());
    }

    #[test]
    fn optional_ffmpeg_writes_a_private_movie_and_pads_odd_sizes() {
        use std::os::unix::fs::PermissionsExt;
        if !Command::new("ffmpeg")
            .arg("-encoders")
            .output()
            .is_ok_and(|o| String::from_utf8_lossy(&o.stdout).contains(" libx264 "))
        {
            return;
        }
        let dir = env::temp_dir().join(format!("luma-video-test-{}", std::process::id()));
        fs::create_dir(&dir).unwrap();
        let feed = fixture(150);
        *feed.latest.lock().unwrap() = Some((feed.started, vec![250; 13 * 11 * 4]));
        feed.encode(&dir, 13, 11).unwrap();
        let path = fs::read_dir(&dir).unwrap().next().unwrap().unwrap().path();
        let metadata = fs::metadata(&path).unwrap();
        assert_eq!(metadata.permissions().mode() & 0o777, 0o600);
        assert!(metadata.len() > 0);
        if let Ok(probe) = Command::new("ffprobe")
            .args(["-v", "error", "-count_frames", "-show_entries"])
            .args(["stream=codec_name,width,height,nb_read_frames,avg_frame_rate"])
            .args(["-of", "csv=p=0"])
            .arg(&path)
            .output()
        {
            assert!(probe.status.success());
            assert_eq!(
                String::from_utf8_lossy(&probe.stdout).trim(),
                "h264,14,12,20/1,3"
            );
        }
        fs::remove_file(path).unwrap();
        assert!(fixture(10).encode(&dir, 13, 11).is_err());
        fs::remove_dir(dir).unwrap();
    }
}
