//! One small mailbox for the UI. SQLite writes are transactional, model and
//! media jobs run on separate threads, and all responses return as events.
use crate::{
    audio,
    config::Config,
    domain::Recipe,
    engine, import,
    library::{Change, Destination, Library},
    tuning::Tuning,
};
use anyhow::{Context, Result, ensure};
use serde::Deserialize;
use serde_json::{Value, json};
use std::{
    path::PathBuf,
    sync::{
        Arc,
        atomic::{AtomicBool, AtomicU64, Ordering},
        mpsc::{self, Receiver, Sender},
    },
    thread,
};

mod observer;

#[derive(Deserialize, Debug)]
#[serde(tag = "op", rename_all = "camelCase")]
pub enum Action {
    Refresh,
    PodcastDraft {
        value: Box<crate::podcast::Project>,
    },
    Episode {
        id: i64,
    },
    ScanModels,
    RunModel {
        model: String,
        operation: engine::runtime::Operation,
        job: Option<i64>,
    },
    InstallModel {
        model: String,
    },
    CancelInstall,
    SetModelEnabled {
        model: String,
        enabled: bool,
    },
    CoverPreferences {
        preferences: crate::pictures::Preferences,
    },
    CoverInfo {
        token: u64,
        id: String,
        title: String,
        genre: String,
        music: String,
    },
    CancelCovers {
        track: Option<i64>,
    },
    Resources {
        model: Option<String>,
    },
    Measure {
        id: i64,
        similar: bool,
        token: u64,
    },
    Local {
        token: u64,
        task: crate::local::Task,
    },
    StopLocal {
        token: u64,
    },
    SetLyrics {
        id: i64,
        text: String,
    },
    ReadLyrics {
        path: PathBuf,
    },
    StopMeasurement {
        token: u64,
    },
    Edit {
        #[serde(flatten)]
        selection: Selection,
        fields: Value,
        #[serde(default)]
        transform: crate::media::Transform,
    },
    CheckMedia,
    RelinkMedia {
        ids: Vec<i64>,
        folder: PathBuf,
    },
    Played {
        id: i64,
    },
    Forget {
        #[serde(flatten)]
        selection: Selection,
    },
    Undo,
    Redo,
    Playlist {
        id: Option<i64>,
        name: String,
        #[serde(default)]
        tracks: Vec<i64>,
    },
    Smart {
        id: Option<i64>,
        name: String,
        rule: crate::rules::Rule,
    },
    DeletePlaylist {
        id: i64,
    },
    VoiceCue {
        list: i64,
        cue: crate::voice_cues::Cue,
    },
    RemoveVoiceCue {
        list: i64,
        id: i64,
    },
    Membership {
        list: i64,
        #[serde(flatten)]
        selection: Selection,
        present: bool,
    },
    MoveTrack {
        list: i64,
        id: i64,
        up: Option<bool>,
        target: Option<i64>,
    },
    Preset {
        name: String,
        recipe: Recipe,
    },
    DeletePreset {
        id: i64,
    },
    Draft {
        value: Value,
    },
    VoiceBoards {
        value: Value,
    },
    Tour {
        step: u8,
    },
    Updates {
        request: crate::updates::Request,
    },
    Settings {
        config: Config,
    },
    Tuning {
        model: String,
        settings: Tuning,
    },
    RouterModels,
    CloudUsage {
        since: i64,
    },
    Cloud {
        provider: crate::cloud::Provider,
        operation: crate::cloud::Operation,
        key: Option<crate::cloud::Key>,
    },
    PlanSet {
        brief: Box<crate::dj::Brief>,
        token: u64,
    },
    PlanPlaylistMix {
        mix: crate::dj::PlaylistMix,
        token: u64,
    },
    MixPlaylist {
        mix: crate::dj::PlaylistMix,
        expected: Vec<i64>,
    },
    FinishSet {
        id: i64,
        expected: u32,
        #[serde(default)]
        allow_cloud: bool,
    },
    GenerateSet {
        brief: Box<crate::dj::Brief>,
        playlist: Option<i64>,
        expected: usize,
        #[serde(default)]
        allow_cloud: bool,
    },
    Generate {
        recipe: Recipe,
        #[serde(default)]
        allow_cloud: bool,
        #[serde(default)]
        allow_reference_upload: bool,
        count: u32,
        #[serde(default)]
        compare: Vec<String>,
        #[serde(default)]
        titles: Vec<String>,
        #[serde(default)]
        plan: Option<Box<crate::batch::Plan>>,
        playlist: Option<i64>,
    },
    Cancel {
        id: i64,
    },
    CancelWaiting {
        batch: Option<i64>,
    },
    Retry {
        id: i64,
        #[serde(default)]
        recover_only: bool,
        #[serde(default)]
        allow_cloud: bool,
        #[serde(default)]
        allow_reference_upload: bool,
    },
    Next {
        id: i64,
    },
    Pause {
        paused: bool,
    },
    ClearHistory,
    Cleanup {
        targets: Vec<crate::cleanup::Target>,
    },
    Import {
        paths: Vec<PathBuf>,
    },
    Compare {
        first: i64,
        second: Option<i64>,
        token: u64,
    },
    Analyze {
        path: PathBuf,
    },
    Artwork {
        path: PathBuf,
        token: u64,
    },
    Discover,
    Backup,
    EditAudio {
        id: i64,
        token: u64,
        plan: crate::edit::Plan,
        save: bool,
    },
    SaveEdit {
        token: u64,
    },
    CloseEdit {
        token: u64,
    },
    Export {
        id: i64,
        path: PathBuf,
    },
    ExportDjSet {
        id: i64,
        path: PathBuf,
        format: String,
    },
    ExportMany {
        ids: Vec<i64>,
        path: PathBuf,
        format: String,
        pattern: String,
    },
    ExportList {
        id: i64,
        path: PathBuf,
    },
}

#[derive(Debug, Deserialize)]
#[serde(untagged)]
pub enum Selection {
    Single { id: i64 },
    Multiple { ids: Vec<i64> },
}

impl Selection {
    fn ids(&self) -> &[i64] {
        match self {
            Self::Single { id } => std::slice::from_ref(id),
            Self::Multiple { ids } => ids,
        }
    }
}

enum Message {
    Command(String),
    Update(Value),
    QueueChanged,
    OwnerStopped(Result<()>),
    Close,
}

pub struct Controller {
    sender: Sender<Message>,
    owner: Option<thread::JoinHandle<()>>,
}

type Ui = Box<dyn Fn(Value) + Send>;

impl Controller {
    pub fn new(dir: PathBuf, files: Vec<PathBuf>, ui: Ui) -> Self {
        let (sender, rx) = mpsc::channel();
        let tx = sender.clone();
        let owner = thread::spawn(move || {
            if let Err(e) = run(dir, files, tx, rx, &ui) {
                ui(json!({"event":"error","message":format!("{e:#}")}));
            }
        });
        Self {
            sender,
            owner: Some(owner),
        }
    }
    pub fn send(&self, s: String) {
        let _ = self.sender.send(Message::Command(s));
    }
}

impl Drop for Controller {
    fn drop(&mut self) {
        let _ = self.sender.send(Message::Close);
        if let Some(owner) = self.owner.take() {
            let _ = owner.join();
        }
    }
}

// Keep downloads independent of the render and library workers. Playback,
// browsing and imports stay responsive during builds and network stalls.
struct Installation {
    cancel: Arc<AtomicBool>,
    handle: thread::JoinHandle<()>,
}

struct Desk<'a> {
    mailbox: Sender<Message>,
    updating: bool,
    installation: Option<Installation>,
    lib: Library,
    ui: &'a Ui,
    gpu: Sender<engine::runtime::Request>,
    epoch: Arc<AtomicU64>,
    prepared: Option<String>,
    media: Sender<Action>,
    resources: mpsc::SyncSender<Option<String>>,
    measurement: Arc<AtomicU64>,
    local: Arc<AtomicU64>,
    podcast: Arc<AtomicU64>,
    finish_podcast: bool,
    undo: Vec<Vec<Change>>,
    redo: Vec<Vec<Change>>,
    external_result: (Option<i64>, Option<i64>),
    observer: Option<observer::Observer>,
}

impl Desk<'_> {
    fn updates(&mut self, request: crate::updates::Request) {
        if self.updating {
            return;
        }
        self.updating = true;
        let sender = self.mailbox.clone();
        (self.ui)(json!({"event":"checkingUpdates"}));
        thread::spawn(move || {
            let state = crate::updates::response(request, |tag, percent| {
                let _ = sender.send(Message::Update(json!({
                    "event":"updateDownload", "latest":tag, "percent":percent
                })));
            });
            let _ = sender.send(Message::Update(json!({"event":"updates","value":state})));
        });
    }
    fn queue(&self) -> Result<()> {
        (self.ui)(json!({"event":"queue","value":self.lib.snapshot()?}));
        Ok(())
    }
    fn status(&self) -> Result<()> {
        let mut info = self.lib.config()?.info();
        info["artwork"] = json!(self.lib.artwork_preferences()?);
        info["options"] = self.lib.tunings()?;
        info["writer"] = json!(self.lib.get::<String>("openrouter.model")?);
        info["podcast"] = crate::podcast::status(&self.lib)?;
        info["storage"] = json!(self.lib.dir);
        info["backupFolder"] = json!(self.lib.dir.join("backups").is_dir());
        (self.ui)(json!({"event":"status","value":info}));
        Ok(())
    }
    fn library(&self) -> Result<()> {
        let mut data = self.lib.summary()?;
        data["episodes"] = crate::podcast::history(&self.lib)?;
        data["undo"] = json!(!self.undo.is_empty());
        data["redo"] = json!(!self.redo.is_empty());
        (self.ui)(json!({"event":"library","value":data}));
        Ok(())
    }
    fn refresh(&self) -> Result<()> {
        self.status()?;
        self.library()?;
        self.queue()
    }
    fn background(&self, a: Action) -> Result<()> {
        self.media
            .send(a)
            .map_err(|_| anyhow::anyhow!("Media worker unavailable."))?;
        (self.ui)(json!({"event":"mediaStarted"}));
        Ok(())
    }
    fn start(&mut self) -> Result<()> {
        if let Some(observer) = &mut self.observer {
            observer.requested = true;
            return self.queue();
        }
        self.gpu
            .send(engine::runtime::Request::Queue)
            .context("Generation queue unavailable.")?;
        self.queue()
    }
    fn observe(&mut self, requested: bool) -> Result<()> {
        if self.observer.is_none() {
            self.observer = Some(observer::Observer::new(
                &self.lib.dir,
                self.mailbox.clone(),
            )?);
        }
        if let Some(observer) = &mut self.observer {
            observer.requested |= requested;
        }
        Ok(())
    }
    fn owner_stopped(&mut self, result: Result<()>) -> Result<()> {
        let requested = self.observer.take().is_some_and(|watch| watch.requested);
        result?;
        if requested {
            self.start()?;
        } else {
            match self.lib.reopen_queue()? {
                crate::jobs::Reopened::Following => self.observe(false)?,
                crate::jobs::Reopened::Paused => {
                    (self.ui)(json!({"event":"autoPaused","reopened":true}))
                }
                crate::jobs::Reopened::Idle => {}
            }
        }
        self.update(json!({"event":"following"}))
    }
    fn check_submission(&self, cfg: &crate::config::Config, model: &str) -> Result<()> {
        // A warm worker still owns memory. The renderer checks the device
        // once the previous worker has released its allocations.
        if self.prepared.is_some() {
            cfg.check_setup(model)
        } else {
            cfg.check(model)
        }
    }
    fn release_prepared(&mut self) -> Result<()> {
        if self.prepared.take().is_some() {
            self.epoch.fetch_add(1, Ordering::SeqCst);
            self.gpu
                .send(engine::runtime::Request::Release)
                .context("Generation queue unavailable.")?;
        }
        Ok(())
    }
    fn install(&mut self, model: String) -> Result<()> {
        ensure!(
            self.installation.is_none(),
            "Another model installation is running."
        );
        let tx = self.mailbox.clone();
        let folder = self.lib.dir.clone();
        let cancel = Arc::new(AtomicBool::new(false));
        let stop = cancel.clone();
        (self.ui)(json!({"event":"modelSetup","model":model,"value":{"stage":"checking"}}));
        let handle = thread::spawn(move || {
            let result = Library::open(&folder).and_then(|lib| {
                lib.install_model(&model, &mut |update| {
                    ensure!(!stop.load(Ordering::Relaxed), "Canceled");
                    if !update.is_null() {
                        let _ = tx.send(Message::Update(
                            json!({"event":"modelSetup","model":model,"value":update}),
                        ));
                    }
                    Ok(())
                })
            });
            let canceled = result.is_err() && stop.load(Ordering::Relaxed);
            let _ = tx.send(Message::Update(json!({"event":"modelSetupFinished",
                "model":model, "canceled":canceled, "error":result.err().map(|e| format!("{e:#}"))})));
        });
        self.installation = Some(Installation { cancel, handle });
        Ok(())
    }

    fn command(&mut self, a: Action) -> Result<()> {
        use Action::*;
        match a {
            ScanModels => {
                crate::models::gguf::rescan();
                return self.status();
            }
            RunModel {
                model,
                operation,
                job,
            } => {
                if job.is_none() && operation != engine::runtime::Operation::Start {
                    ensure!(
                        self.prepared.as_deref() == Some(&model),
                        "This model has already stopped. Refresh Model controls."
                    );
                }
                let request =
                    engine::runtime::control(&mut self.lib, operation, &model, job, &self.epoch)?;
                if job.is_none() {
                    self.prepared =
                        (operation != engine::runtime::Operation::Stop).then_some(model);
                }
                self.gpu
                    .send(request)
                    .context("Generation queue unavailable.")?;
                return self.queue();
            }
            InstallModel { model } => return self.install(model),
            CancelInstall => {
                if let Some(install) = &self.installation {
                    install.cancel.store(true, Ordering::Relaxed);
                }
                return Ok(());
            }
            SetModelEnabled { model, enabled } => {
                self.lib.enable_model(&model, enabled)?;
                if !enabled && self.prepared.as_deref() == Some(&model) {
                    self.release_prepared()?;
                }
                if crate::models::is_artwork(&model) {
                    self.queue()?;
                }
                self.status()?;
                (self.ui)(json!({"event":"modelEnabled","model":model,"enabled":enabled}));
                return Ok(());
            }
            CoverPreferences { preferences } => {
                self.lib.set_artwork_preferences(&preferences)?;
                self.status()?;
                return self.queue();
            }
            CoverInfo {
                token,
                id,
                title,
                genre,
                music,
            } => {
                (self.ui)(json!({"event":"coverInfo","token":token,
                    "suggestion":crate::pictures::suggestion(&title,&genre,&music),
                    "saved":self.lib.saved_cover(&id)?}));
                return Ok(());
            }
            CancelCovers { track } => {
                self.lib.cancel_covers(track)?;
                return self.queue();
            }
            Local { token, ref task } => {
                ensure!(token != 0, "Invalid task identifier.");
                if let crate::local::Task::Podcast { request } = task {
                    self.finish_podcast = matches!(
                        request.as_ref(),
                        crate::podcast::Task::Render { .. }
                            | crate::podcast::Task::SaveVoice { .. }
                            | crate::podcast::Task::Install { .. }
                            | crate::podcast::Task::InstallWriter { .. }
                    );
                    self.podcast.store(token, Ordering::Relaxed)
                } else {
                    self.local.store(token, Ordering::Relaxed)
                }
                return self.background(a);
            }
            CloudUsage { since } => {
                (self.ui)(
                    json!({"event":"cloudUsage","value":crate::cloud::usage::summary(&self.lib,since)?}),
                );
                return Ok(());
            }
            StopLocal { token } => {
                let _ =
                    self.podcast
                        .compare_exchange(token, 0, Ordering::Relaxed, Ordering::Relaxed);
                let _ = self
                    .local
                    .compare_exchange(token, 0, Ordering::Relaxed, Ordering::Relaxed);
                return Ok(());
            }
            Measure { token, .. } => {
                self.measurement.store(token, Ordering::Relaxed);
                return self.background(a);
            }
            StopMeasurement { token } => {
                let _ = self.measurement.compare_exchange(
                    token,
                    0,
                    Ordering::Relaxed,
                    Ordering::Relaxed,
                );
                return Ok(());
            }
            Resources { model } => {
                // Coalesce refreshes. Sampling must remain responsive while
                // a writing or stem model is busy on the media thread.
                let _ = self.resources.try_send(model);
                return Ok(());
            }
            Refresh => return self.refresh(),
            SetLyrics { id, text } => {
                let cues = crate::lyrics::parse(&text)?;
                return self.command(Edit {
                    selection: Selection::Single { id },
                    fields: json!({"cues":cues}),
                    transform: Default::default(),
                });
            }
            Edit {
                selection,
                fields,
                transform,
            } => {
                let mut c = self.lib.edit_tracks(selection.ids(), &fields, &transform)?;
                c.retain(|change| change.before != change.after);
                let changed = c.len();
                if !c.is_empty() {
                    self.undo.push(c);
                    if self.undo.len() > 100 {
                        self.undo.remove(0);
                    }
                    self.redo.clear();
                }
                if changed > 0
                    && (fields.get("artwork").is_some()
                        || fields.get("cover").is_some()
                        || fields["trashed"] == true)
                {
                    self.queue()?;
                }
                match selection {
                    Selection::Single { id } => {
                        (self.ui)(json!({"event":"edited","id":id,"fields":fields}))
                    }
                    Selection::Multiple { ids } => (self.ui)(
                        json!({"event":"batchEdited","ids":ids,"fields":fields,"changed":changed}),
                    ),
                }
            }
            Played { id } => {
                let (played, plays) = self.lib.record_play(id)?;
                (self.ui)(json!({"event":"playCount","id":id,"played":played,"plays":plays}));
                return Ok(());
            }
            Forget { selection } => {
                self.lib.forget(selection.ids())?;
                let ids: std::collections::HashSet<_> = selection.ids().iter().copied().collect();
                self.undo
                    .retain(|batch| batch.iter().all(|c| !ids.contains(&c.id)));
                self.redo
                    .retain(|batch| batch.iter().all(|c| !ids.contains(&c.id)));
                self.queue()?;
                (self.ui)(json!({"event":"forgotten","count":ids.len()}));
            }
            Undo | Redo => {
                let reverse = matches!(a, Undo);
                let (src, dst) = if reverse {
                    (&mut self.undo, &mut self.redo)
                } else {
                    (&mut self.redo, &mut self.undo)
                };
                if let Some(c) = src.last() {
                    self.lib.apply(c, reverse)?;
                    dst.push(src.pop().unwrap());
                }
            }
            Playlist { id, name, tracks } => {
                let list = self.lib.playlist(id, &name, &tracks)?;
                self.library()?;
                (self.ui)(json!({"event":"playlistSaved","id":list}));
                return Ok(());
            }
            Smart { id, name, rule } => {
                let id = self.lib.smart(id, &name, &rule)?;
                self.library()?;
                (self.ui)(json!({"event":"smartSaved","id":id}));
                return Ok(());
            }
            DeletePlaylist { id } => {
                self.lib.remove_playlist(id)?;
                self.queue()?;
            }
            VoiceCue { list, cue } => {
                let id = self.lib.save_cue(list, &cue)?;
                self.library()?;
                (self.ui)(json!({"event":"voiceCueSaved","id":id,"list":list}));
                return Ok(());
            }
            RemoveVoiceCue { list, id } => self.lib.remove_cue(list, id)?,
            Membership {
                list,
                selection,
                present,
            } => {
                self.lib.membership(list, selection.ids(), present)?;
            }
            MoveTrack {
                list,
                id,
                up,
                target,
            } => {
                let dest = if let Some(target) = target {
                    Destination::Track(target)
                } else {
                    Destination::Adjacent(up.context("Choose a direction.")?)
                };
                self.lib.move_track(list, id, dest)?;
            }
            Preset { name, recipe } => {
                self.lib.save_preset(&name, &recipe)?;
                (self.ui)(json!({"event":"presetSaved"}));
            }
            DeletePreset { id } => self.lib.remove_preset(id)?,
            Draft { value } => return self.lib.set("draft", &value),
            VoiceBoards { value } => return self.lib.set("voice.boards", &value),
            PodcastDraft { value } => {
                value.check_limits()?;
                return self.lib.set("podcast.draft", &value);
            }
            Episode { id } => {
                (self.ui)(
                    json!({"event":"episode","value":crate::podcast::episode(&self.lib,id)?}),
                );
                return Ok(());
            }
            Tour { step } => {
                ensure!(step <= 7, "Invalid tour step.");
                return self.lib.set("tour.step", &step);
            }
            Updates { request } => {
                self.updates(request);
                return Ok(());
            }
            Settings { config } => {
                ensure!(
                    self.installation.is_none() || self.lib.config()?.models == config.models,
                    "Wait for setup to finish or cancel it before changing the models folder."
                );
                config.validate()?;
                let previous = self.lib.config()?;
                if previous.models != config.models
                    || previous.gguf_backend != config.gguf_backend
                    || previous.gguf_gpu != config.gguf_gpu
                {
                    self.release_prepared()?;
                    crate::models::gguf::rescan();
                }
                self.lib.set("config", &config)?;
                self.status()?;
                (self.ui)(json!({"event":"settingsSaved"}));
                return Ok(());
            }
            Tuning { model, settings } => {
                self.lib.set_tuning(&model, &settings)?;
                self.status()?;
                (self.ui)(json!({"event":"tuningSaved","model":model}));
                return Ok(());
            }
            FinishSet {
                id,
                expected,
                allow_cloud,
            } => {
                self.lib.finish_set(id, expected, allow_cloud)?;
                return self.start();
            }
            PlanSet { brief, token } => {
                let reply = match self.lib.plan_set(*brief) {
                    Ok(plan) => json!({"event":"setPlan","token":token,"plan":plan}),
                    Err(e) => json!({"event":"setPlan","token":token,"error":format!("{e:#}")}),
                };
                (self.ui)(reply);
                return Ok(());
            }
            PlanPlaylistMix { mix, token } => {
                let reply = match mix.preview(&self.lib.db) {
                    Ok(plan) => json!({"event":"playlistMixPlan","token":token,"plan":plan}),
                    Err(e) => {
                        json!({"event":"playlistMixPlan","token":token,"error":format!("{e:#}")})
                    }
                };
                (self.ui)(reply);
                return Ok(());
            }
            MixPlaylist { mix, expected } => {
                let queued = mix.enqueue(&mut self.lib, &expected)?;
                self.start()?;
                (self.ui)(json!({"event":"playlistMixQueued","value":queued}));
                return Ok(());
            }
            GenerateSet {
                brief,
                playlist,
                expected,
                allow_cloud,
            } => {
                let plan = self.lib.plan_set(*brief)?;
                ensure!(
                    expected == plan.parts.len(),
                    "Review the updated track count first."
                );
                self.check_submission(&self.lib.config()?, &plan.brief.model)?;
                let first = &plan.parts[0].recipe;
                crate::cloud::authorize(first, allow_cloud, false)?;
                crate::cloud::preflight(&self.lib.dir, first)?;
                let queued = self.lib.enqueue_set(&plan, allow_cloud, playlist)?;
                self.library()?;
                self.start()?;
                (self.ui)(json!({"event":"setQueued","value":queued}));
                return Ok(());
            }
            Generate {
                allow_cloud,
                allow_reference_upload,
                recipe,
                count,
                compare,
                titles,
                plan,
                playlist,
            } => {
                let cfg = self.lib.config()?;
                crate::cloud::authorize(&recipe, allow_cloud, allow_reference_upload)?;
                self.check_submission(&cfg, &recipe.model)?;
                for other in &compare {
                    self.check_submission(&cfg, other)?;
                }
                let (ids, destination) = self.lib.enqueue_batch(
                    recipe,
                    count,
                    playlist,
                    &compare,
                    &titles,
                    plan.as_deref(),
                )?;
                if plan.is_some() && playlist.is_none() {
                    self.library()?;
                }
                self.start()?;
                (self.ui)(
                    json!({"event":"enqueued","ids":ids,"playlist":destination,"planned":plan.is_some()}),
                );
                return Ok(());
            }
            Cancel { id } => {
                self.lib.cancel_job(id)?;
                return self.queue();
            }
            CancelWaiting { batch } => {
                self.lib.cancel_waiting(batch)?;
                return self.queue();
            }
            Retry {
                id,
                recover_only,
                allow_cloud,
                allow_reference_upload,
            } => {
                crate::cloud::authorize(
                    &self.lib.job(id)?.recipe,
                    allow_cloud,
                    allow_reference_upload || recover_only,
                )?;
                self.lib.retry(id, recover_only)?;
                return self.start();
            }
            Next { id } => {
                self.lib.move_next(id)?;
                return self.queue();
            }
            Pause { paused } => {
                self.lib.set("paused", &paused)?;
                return if paused { self.queue() } else { self.start() };
            }
            ClearHistory => {
                self.lib.clear_history()?;
                return self.queue();
            }
            Cleanup { targets } => {
                let value = self.lib.cleanup(&targets)?;
                (self.ui)(json!({"event":"cleaned","value":value}));
                self.library()?;
                return self.queue();
            }
            RouterModels
            | CheckMedia
            | RelinkMedia { .. }
            | Cloud { .. }
            | Import { .. }
            | Compare { .. }
            | Analyze { .. }
            | ReadLyrics { .. }
            | Artwork { .. }
            | Discover
            | Backup
            | EditAudio { .. }
            | SaveEdit { .. }
            | CloseEdit { .. }
            | Export { .. }
            | ExportDjSet { .. }
            | ExportMany { .. }
            | ExportList { .. } => {
                return self.background(a);
            }
        }
        self.library()
    }
    fn update(&mut self, e: Value) -> Result<()> {
        match e["event"].as_str() {
            Some("modelState")
                if e["state"] == "idle"
                    && e["epoch"].as_u64() == Some(self.epoch.load(Ordering::SeqCst)) =>
            {
                self.prepared = None;
            }
            Some("updates") => self.updating = false,
            Some("modelSetupFinished") => {
                self.installation = None;
                self.status()?;
            }
            Some("renderBusy") => return self.observe(true),
            Some("following") => {
                // A previous window or a CLI process may still own the GPU.
                // Refresh the library only as new results become available.
                let state = self.lib.snapshot()?;
                let latest = state["jobs"]
                    .as_array()
                    .and_then(|jobs| jobs.iter().find_map(|job| job["track"].as_i64()));
                let results = (latest, state["cover"]["track"].as_i64());
                if results != self.external_result {
                    self.library()?;
                    self.external_result = results;
                }
                (self.ui)(json!({"event":"queue","value":state}));
                return Ok(());
            }
            Some("queue") => return self.queue(),
            Some("rendered" | "coverFinished") => {
                self.queue()?;
                self.library()?;
            }
            Some("imported" | "audioSaved" | "relinked") => self.library()?,
            Some("localResult") if e["value"]["savedVoice"] == true => self.library()?,
            Some("index") if e["refresh"] == true => self.library()?,
            _ => {}
        }
        (self.ui)(e);
        Ok(())
    }
}

// A draft can be autosaved during setup. Decide whether this is a new
// library once, then keep tour progress separate from the music draft.
fn tour_step(lib: &Library) -> Result<u8> {
    if let Some(step) = lib.get::<u8>("tour.step")? {
        return Ok(step);
    }
    let returning: bool = lib.db.query_row(
        "SELECT EXISTS(SELECT 1 FROM settings WHERE key IN ('draft','config'))
             OR EXISTS(SELECT 1 FROM tracks) OR EXISTS(SELECT 1 FROM jobs)
             OR EXISTS(SELECT 1 FROM playlists) OR EXISTS(SELECT 1 FROM presets)",
        [],
        |row| row.get(0),
    )?;
    let step = u8::from(!returning);
    lib.set("tour.step", &step)?;
    Ok(step)
}

fn run(
    dir: PathBuf,
    files: Vec<PathBuf>,
    sender: Sender<Message>,
    rx: Receiver<Message>,
    ui: &Ui,
) -> Result<()> {
    let lib = Library::open(&dir)?;
    let (gpu, work) = mpsc::channel();
    let epoch = Arc::new(AtomicU64::new(0));
    let (media, io) = mpsc::channel();
    let (resources, samples) = mpsc::sync_channel(1);
    let measurement = Arc::new(AtomicU64::new(0));
    let local = Arc::new(AtomicU64::new(0));
    let podcast = Arc::new(AtomicU64::new(0));
    let mut desk = Desk {
        mailbox: sender.clone(),
        updating: false,
        installation: None,
        local: local.clone(),
        podcast: podcast.clone(),
        finish_podcast: false,
        measurement: measurement.clone(),
        lib,
        ui,
        gpu,
        epoch: epoch.clone(),
        prepared: None,
        media,
        resources,
        undo: vec![],
        redo: vec![],
        external_result: (None, None),
        observer: None,
    };
    // Restore before the first snapshot and before accepting user commands.
    // Opening a library never hands it to the generation worker.
    let reopened = desk.lib.reopen_queue()?;
    if reopened == crate::jobs::Reopened::Following {
        desk.observe(false)?;
    }
    desk.refresh()?;
    ui(
        json!({"event":"draft","value":desk.lib.get::<Value>("draft")?.unwrap_or(Value::Null),
        "podcast":desk.lib.get::<Value>("podcast.draft")?,
        "voiceBoards":desk.lib.get::<Value>("voice.boards")?,
        "tour":tour_step(&desk.lib)?}),
    );
    let updates = crate::updates::status();
    ui(json!({"event":"updates","value":updates}));
    if updates["automatic"] == true && updates["phase"] == "idle" {
        desk.updates(crate::updates::Request::Download);
    }
    let tx = sender.clone();
    let folder = dir.clone();
    let gpu_thread = thread::spawn(move || {
        // On Linux nice is per thread. Helpers inherit this lower priority,
        // while the Qt event loop and control channel keep theirs.
        let _ = rustix::process::nice(5);
        let notify = |e| {
            let _ = tx.send(Message::Update(e));
        };
        engine::runtime::serve(&folder, work, &epoch, &notify);
    });
    let folder = dir.clone();
    let tx = sender.clone();
    let sampler = thread::spawn(move || {
        while let Ok(model) = samples.recv() {
            let data = Library::open(&folder)
                .and_then(|lib| lib.config())
                .ok()
                .map(|cfg| crate::session::resources(&folder, &cfg, model.as_deref()));
            let _ = tx.send(Message::Update(json!({"event":"resources","value":data})));
        }
    });
    let media_thread = thread::spawn(move || {
        let _ = rustix::process::nice(5);
        if let Err(e) =
            Library::open(&dir).and_then(|lib| crate::backup::automatic(&lib, crate::domain::now()))
        {
            let _ = sender.send(Message::Update(
                json!({"event":"backupError","message":format!("{e:#}")}),
            ));
        }
        let mut preview = None;
        for a in io {
            let emit = |e| {
                let _ = sender.send(Message::Update(e));
            };
            if let Action::Local { token, task } = a {
                let owner = if matches!(task, crate::local::Task::Podcast { .. }) {
                    &podcast
                } else {
                    &local
                };
                let current = || owner.load(Ordering::Relaxed) == token;
                let mut report = |stage: &str, fraction: f32| -> Result<()> {
                    ensure!(current(), "Canceled");
                    if !stage.is_empty() {
                        emit(
                            json!({"event":"localProgress","token":token,"stage":stage,"progress":fraction}),
                        );
                    }
                    Ok(())
                };
                if current() {
                    let result = Library::open(&dir)
                        .and_then(|lib| task.execute(&lib, token, &mut report, &mut preview));
                    if current() {
                        emit(match result {
                            Ok(v) => json!({"event":"localResult","token":token,"value":v}),
                            Err(e) => {
                                json!({"event":"localResult","token":token,"error":format!("{e:#}")})
                            }
                        });
                    } else if preview.as_ref().is_some_and(|p| p.token == token) {
                        preview = None;
                    }
                }
                emit(json!({"event":"mediaFinished","token":token}));
                continue;
            }
            if let Action::Measure { id, similar, token } = a {
                let current = || measurement.load(Ordering::Relaxed) == token;
                if current() {
                    let result=Library::open(&dir).and_then(|lib|crate::analysis::analyze(&lib,id,similar,|n,total|{
                        if !current(){return false;}
                        emit(json!({"event":"scanProgress","token":token,"number":n,"total":total}));
                        true
                    }));
                    if current() {
                        let e = match result {
                            Ok(v) => json!({"event":"measurement","token":token,"value":v}),
                            Err(e) => {
                                json!({"event":"measurement","token":token,"error":format!("{e:#}")})
                            }
                        };
                        emit(e);
                    }
                }
                emit(json!({"event":"mediaFinished"}));
                continue;
            }
            let res = Library::open(&dir).and_then(|lib| do_media(&lib, a, &emit, &mut preview));
            match res {
                Ok(v) => emit(v),
                Err(e) => emit(json!({"event":"error","message":format!("{e:#}")})),
            }
            emit(json!({"event":"mediaFinished"}));
        }
    });
    if reopened == crate::jobs::Reopened::Paused {
        ui(json!({"event":"autoPaused","reopened":true}));
    }
    if desk.lib.get::<bool>("indexed")? != Some(true)
        && desk.lib.config()?.models.join("test_outputs").is_dir()
    {
        desk.background(Action::Discover)?;
    }
    if !files.is_empty() {
        desk.background(Action::Import { paths: files })?;
    }
    for msg in rx {
        let result = match msg {
            Message::Command(s) => serde_json::from_str(&s)
                .map_err(anyhow::Error::from)
                .and_then(|a| desk.command(a)),
            Message::Update(e) => desk.update(e),
            Message::QueueChanged => {
                if let Some(observer) = &desk.observer {
                    observer.acknowledge();
                }
                desk.update(json!({"event":"following"}))
            }
            Message::OwnerStopped(result) => desk.owner_stopped(result),
            Message::Close => break,
        };
        if let Err(e) = result {
            ui(json!({"event":"error","message":format!("{e:#}")}));
        }
    }
    desk.epoch.fetch_add(1, Ordering::SeqCst);
    desk.measurement.store(0, Ordering::Relaxed);
    desk.local.store(0, Ordering::Relaxed);
    if !desk.finish_podcast {
        desk.podcast.store(0, Ordering::Relaxed);
    }
    // The desktop offers "Finish and quit" for active work, including
    // setup. Only an explicit cancel should interrupt an approved download.
    let installation = desk.installation.take();
    drop(desk);
    if let Some(task) = installation {
        let _ = task.handle.join();
    }
    let _ = gpu_thread.join();
    let _ = media_thread.join();
    let _ = sampler.join();
    Ok(())
}

fn do_media(
    lib: &Library,
    a: Action,
    emit: &dyn Fn(Value),
    preview: &mut Option<crate::edit::Preview>,
) -> Result<Value> {
    let progress = |done: usize, total: usize| {
        emit(
            json!({"event":"index","done":done,"total":total,"refresh":done==1||done.is_multiple_of(10)}),
        )
    };
    match a {
        Action::CheckMedia => {
            Ok(json!({"event":"mediaReport","issues":crate::media::check_files(lib)?}))
        }
        Action::RelinkMedia { ids, folder } => {
            crate::media::relink(lib, &ids, &folder)?;
            Ok(json!({"event":"relinked","count":ids.len()}))
        }
        Action::RouterModels => Ok(match crate::cloud::router::models() {
            Ok(list) => json!({"event":"routerModels","models":list}),
            Err(e) => json!({"event":"routerModels","error":e.to_string()}),
        }),
        Action::Cloud {
            provider,
            operation,
            key,
        } => Ok(crate::cloud::event(&lib.dir, provider, operation, key)),
        Action::Discover => {
            let result = import::discover(lib, progress)?;
            if result["errors"].as_array().is_some_and(Vec::is_empty) {
                lib.set("indexed", &true)?;
            }
            Ok(json!({"event":"imported","discover":true,"value":result}))
        }
        Action::ReadLyrics { path } => {
            Ok(json!({"event":"lyricsRead","path":path,"text":crate::lyrics::read(&path)?}))
        }
        Action::Artwork { path, token } => {
            let id = crate::artwork::cache(&lib.dir, &path, None)?;
            Ok(json!({"event":"artwork","id":id,"path":path,"token":token}))
        }
        Action::Compare {
            first,
            second,
            token,
        } => Ok(
            crate::listen::compare(lib, first, second, token).unwrap_or_else(
                |e| json!({"event":"audition","token":token,"error":format!("{e:#}")}),
            ),
        ),
        Action::Analyze { path } => {
            ensure!(audio::audio_file(&path), "Choose an audio file.");
            let mut t = audio::inspect(&path)?;
            t.wave = audio::waveform(&t)?;
            ensure!(t.wave.bytes().any(|b| b > 48), "The reference is silent.");
            Ok(json!({"event":"reference","track":t,"path":path}))
        }
        Action::Import { paths } => {
            let result = import::import(lib, &paths, false, progress)?;
            Ok(json!({"event":"imported","value":result}))
        }
        Action::EditAudio {
            id,
            token,
            plan,
            save,
        } => {
            *preview = None;
            let render = crate::edit::prepare(lib, id, &plan, token)?;
            if save {
                Ok(json!({"event":"audioSaved","token":token,"value":render.save(lib)?}))
            } else {
                let result = json!({"event":"audioPreview","token":token,"tracks":render.parts});
                *preview = Some(render);
                Ok(result)
            }
        }
        Action::SaveEdit { token } => {
            let render = preview
                .as_ref()
                .filter(|p| p.token == token)
                .context("Preview is no longer available. Preview your changes again.")?;
            let value = render.save(lib)?;
            *preview = None;
            Ok(json!({"event":"audioSaved","token":token,"value":value}))
        }
        Action::CloseEdit { token } => {
            if preview.as_ref().is_some_and(|p| p.token == token) {
                *preview = None;
            }
            Ok(json!({"event":"previewClosed","token":token}))
        }
        Action::Backup => Ok(json!({"event":"backupComplete","path":crate::backup::manual(lib)?})),
        Action::Export { id, path } => {
            let dest = audio::export(&lib.track(id)?, &path, &lib.dir)?;
            Ok(json!({"event":"exported","path":dest}))
        }
        Action::ExportDjSet { id, path, format } => {
            let dest = crate::dj::export(lib, id, &path, &format, |n, count| {
                emit(json!({"event":"exportProgress","number":n,"total":count}))
            })?;
            Ok(json!({"event":"copies","path":dest}))
        }
        Action::ExportMany {
            ids,
            path,
            format,
            pattern,
        } => {
            let dest = crate::bulk::export(lib, &ids, &path, &format, &pattern, |n, count| {
                emit(json!({"event":"exportProgress","number":n,"total":count}))
            })?;
            Ok(json!({"event":"copies","path":dest,"count":ids.len()}))
        }
        Action::ExportList { id, path } => {
            export_playlist(lib, id, &path)?;
            Ok(json!({"event":"exported","path":path}))
        }
        _ => anyhow::bail!("Unknown media operation."),
    }
}

pub fn export_playlist(lib: &Library, id: i64, path: &std::path::Path) -> Result<()> {
    use std::io::Write;
    let playlist = lib
        .playlists()?
        .into_iter()
        .find(|p| p.id == id)
        .context("Playlist is unavailable.")?;
    let path = std::path::absolute(path)?;
    ensure!(
        path.extension()
            .is_some_and(|ext| ext == "m3u8" || ext == "m3u"),
        "Use an .m3u8 playlist filename."
    );
    ensure!(
        !path.try_exists()?,
        "Choose a new name to keep the original."
    );
    let mut file = tempfile::NamedTempFile::new_in(path.parent().context("Missing folder.")?)?;
    writeln!(file, "#EXTM3U")?;
    for track in playlist.members {
        let t = lib.track(track)?;
        if t.meta.trashed || t.meta.review == "archive" {
            continue;
        }
        ensure!(
            !t.path.to_string_lossy().contains(['\n', '\r']),
            "The track path cannot contain a newline."
        );
        writeln!(
            file,
            "#EXTINF:{},{}\n{}",
            t.duration.round(),
            t.meta.title.replace(['\r', '\n'], " "),
            t.path.display()
        )?;
    }
    file.as_file().sync_all()?;
    file.persist_noclobber(&path)?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::domain::{Metadata, Track};
    use std::time::{Duration, Instant};

    fn event(rx: &Receiver<Value>, name: &str) -> Result<Value> {
        loop {
            let e = rx.recv_timeout(std::time::Duration::from_secs(4))?;
            ensure!(e["event"] != "error", "{}", e["message"]);
            if e["event"] == name {
                return Ok(e);
            }
        }
    }

    #[test]
    fn welcome_resumes_independently_of_a_draft_and_skips_upgrades() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let lib = Library::open(tmp.path())?;
        lib.set("indexed", &true)?;
        for (expected, next) in [(1, 4), (4, 7), (7, 0), (0, 0)] {
            let (tx, rx) = mpsc::channel();
            let desktop = Controller::new(
                tmp.path().into(),
                vec![],
                Box::new(move |e| {
                    let _ = tx.send(e);
                }),
            );
            assert_eq!(event(&rx, "draft")?["tour"], expected);
            desktop.send(json!({"op":"draft","value":{"volume":0.5}}).to_string());
            desktop.send(json!({"op":"tour","step":next}).to_string());
            drop(desktop);
            assert_eq!(tour_step(&lib)?, next);
            assert_eq!(lib.get::<Value>("draft")?.unwrap()["volume"], 0.5);
        }
        let old = tempfile::tempdir()?;
        let previous = Library::open(old.path())?;
        previous.set("draft", &json!({"volume":0.8}))?;
        assert_eq!(tour_step(&previous)?, 0);
        Ok(())
    }

    #[test]
    fn opening_and_refreshing_publish_a_paused_queue_without_starting_it() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let mut lib = Library::open(tmp.path())?;
        lib.set("indexed", &true)?;
        let ids = lib.enqueue(
            Recipe {
                prompt: "Gentle layers".into(),
                ..Default::default()
            },
            2,
            None,
            &[],
        )?;
        let (tx, rx) = mpsc::channel();
        let desktop = Controller::new(
            tmp.path().into(),
            vec![],
            Box::new(move |e| {
                let _ = tx.send(e);
            }),
        );
        assert_eq!(event(&rx, "queue")?["value"]["paused"], true);
        assert_eq!(event(&rx, "autoPaused")?["reopened"], true);
        desktop.send(json!({"op":"refresh"}).to_string());
        assert_eq!(event(&rx, "queue")?["value"]["paused"], true);
        drop(desktop);
        for id in ids {
            let job = lib.job(id)?;
            assert_eq!(job.state, "queued");
            assert_eq!(job.started, 0);
        }
        Ok(())
    }

    #[test]
    fn reopening_during_background_render_follows_each_result() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let mut lib = Library::open(tmp.path())?;
        lib.set("indexed", &true)?;
        let lock = std::fs::File::create(tmp.path().join("render.lock"))?;
        lock.lock()?;
        let recipe = Recipe {
            prompt: "Gentle layers".into(),
            ..Default::default()
        };
        let ids = lib.enqueue(recipe, 2, None, &[])?;
        lib.claim()?.context("No first job")?;
        let (tx, rx) = mpsc::channel();
        let desktop = Controller::new(
            tmp.path().to_owned(),
            vec![],
            Box::new(move |msg| {
                let _ = tx.send(msg);
            }),
        );
        let lock_guard = lock;
        event(&rx, "draft")?;
        event(&rx, "queue")?;
        let track = |name: &str| Track {
            path: tmp.path().join(format!("{name}.flac")),
            meta: Metadata {
                title: name.into(),
                ..Default::default()
            },
            ..Default::default()
        };
        lib.finish_track(ids[0], &track("First"))?;
        lib.claim()?.context("No second job")?;
        lock_guard.set_modified(std::time::SystemTime::now())?;
        // A window still editing a draft must see the other window's result.
        let deadline = Instant::now() + Duration::from_secs(4);
        let first = loop {
            ensure!(Instant::now() < deadline, "Background result was starved");
            desktop.send(json!({"op":"draft","value":{"volume":0.5}}).to_string());
            match rx.recv_timeout(Duration::from_millis(200)) {
                Ok(e) if e["event"] == "library" => break e,
                Ok(e) => ensure!(e["event"] != "error", "{}", e["message"]),
                Err(mpsc::RecvTimeoutError::Timeout) => {}
                Err(e) => return Err(e.into()),
            }
        };
        assert_eq!(first["value"]["tracks"][0]["meta"]["title"], "First");
        assert!(lib.running(ids[1])?);
        lib.finish_track(ids[1], &track("Second"))?;
        drop(lock_guard);
        let both = event(&rx, "library")?;
        assert_eq!(both["value"]["tracks"].as_array().unwrap().len(), 2);
        drop(desktop);
        Ok(())
    }

    #[test]
    fn desktop_plans_without_an_installed_music_model_or_audio_job() -> Result<()> {
        let temp = tempfile::tempdir()?;
        let lib = Library::open(temp.path())?;
        lib.set("indexed", &true)?;
        let (tx, rx) = mpsc::channel();
        let desktop = Controller::new(
            temp.path().into(),
            vec![],
            Box::new(move |msg| {
                let _ = tx.send(msg);
            }),
        );
        event(&rx, "draft")?;
        let recipe = json!({"model":"turbo","prompt":"Gentle keys at 118 BPM","genre":"Deep House","title":"Train Windows","seconds":180});
        desktop.send(
            json!({"op":"local","token":7,"task":{"kind":"planBatch","request":{
                "recipe":recipe,"count":4,"mode":"collection","diversity":80,"writer":"instant"
            }}})
            .to_string(),
        );
        let reply = event(&rx, "localResult")?;
        assert_eq!(reply["token"], 7);
        assert_eq!(reply["value"]["tempoLocked"], true);
        assert_eq!(reply["value"]["keyLocked"], false);
        let value = &reply["value"]["plan"];
        assert_eq!(value["tracks"].as_array().unwrap().len(), 4);
        assert_eq!(value["tracks"][0]["bpm"], 118);
        let action: Action = serde_json::from_value(json!({"op":"generate","recipe":recipe,
            "plan":value,"count":4,"playlist":null}))?;
        assert!(matches!(action, Action::Generate { plan: Some(_), .. }));
        assert!(lib.jobs()?.is_empty() && lib.playlists()?.is_empty());
        Ok(())
    }

    #[test]
    fn desktop_messages_round_trip_through_sqlite() -> Result<()> {
        let temp = tempfile::tempdir()?;
        let lib = Library::open(temp.path())?;
        lib.set("indexed", &true)?;
        for i in 1..=3 {
            lib.add_track(&Track {
                path: temp.path().join(format!("Song {i}.flac")),
                meta: Metadata {
                    title: format!("Song {i}"),
                    ..Default::default()
                },
                ..Default::default()
            })?;
        }
        let (tx, rx) = mpsc::channel();
        let desktop = Controller::new(
            temp.path().into(),
            vec![],
            Box::new(move |msg| {
                let _ = tx.send(msg);
            }),
        );
        event(&rx, "draft")?;
        let send = |v: Value| desktop.send(v.to_string());
        send(json!({"op":"edit","id":2,"fields":{"title":"New name"}}));
        event(&rx, "edited")?;
        assert_eq!(lib.track(2)?.meta.title, "New name");
        event(&rx, "library")?;
        send(json!({"op":"edit","ids":[1,2],"fields":{"genre":"Pop"}}));
        event(&rx, "batchEdited")?;
        let state = event(&rx, "library")?;
        assert_eq!(state["value"]["undo"], true);
        send(json!({"op":"undo"}));
        event(&rx, "library")?;
        assert_eq!(lib.track(1)?.meta.genre, "");
        assert_eq!(lib.track(2)?.meta.genre, "");
        send(json!({"op":"redo"}));
        event(&rx, "library")?;
        assert_eq!(lib.track(2)?.meta.genre, "Pop");
        send(json!({"op":"playlist","id":null,"name":"Favorites","tracks":[2,1]}));
        let list = event(&rx, "playlistSaved")?["id"].as_i64().unwrap();
        send(json!({"op":"membership","list":list,"id":3,"present":true}));
        event(&rx, "library")?;
        send(json!({"op":"moveTrack","list":list,"id":3,"target":2}));
        event(&rx, "library")?;
        assert_eq!(lib.playlists()?[0].members, vec![3, 2, 1]);
        send(json!({"op":"moveTrack","list":list,"id":1,"up":true}));
        event(&rx, "library")?;
        assert_eq!(lib.playlists()?[0].members, vec![3, 1, 2]);
        send(json!({"op":"membership","list":list,"ids":[3,1],"present":false}));
        event(&rx, "library")?;
        assert_eq!(lib.playlists()?[0].members, vec![2]);
        send(json!({"op":"edit","ids":[3,1],"fields":{"rating":5,"review":"shortlist"}}));
        event(&rx, "batchEdited")?;
        event(&rx, "library")?;
        assert_eq!(lib.track(3)?.meta.review, "shortlist");
        send(json!({"op":"undo"}));
        event(&rx, "library")?;
        assert_eq!(lib.track(1)?.meta.rating, 0);
        send(json!({"op":"redo"}));
        event(&rx, "library")?;
        assert_eq!(lib.track(1)?.meta.rating, 5);
        send(
            json!({"op":"edit","ids":[3,1],"fields":{"artist":"DJ","tags":"Neon"},
             "transform":{"first":4,"pattern":"{number} {title}","append_tags":true}}),
        );
        event(&rx, "batchEdited")?;
        event(&rx, "library")?;
        assert_eq!(lib.track(3)?.meta.title, "04 Song 3");
        assert_eq!(lib.track(1)?.meta.title, "05 Song 1");
        send(json!({"op":"undo"}));
        event(&rx, "library")?;
        assert_eq!(lib.track(3)?.meta.title, "Song 3");
        assert_eq!(lib.track(1)?.meta.artist, "");
        send(json!({"op":"checkMedia"}));
        assert_eq!(event(&rx, "mediaReport")?["issues"]["1"], "missing");
        send(json!({"op":"edit","ids":[3,1],"fields":{"trashed":true}}));
        event(&rx, "batchEdited")?;
        event(&rx, "library")?;
        send(json!({"op":"forget","ids":[3,1]}));
        assert_eq!(event(&rx, "forgotten")?["count"], 2);
        event(&rx, "library")?;
        assert_eq!(lib.tracks()?.len(), 1);
        send(json!({"op":"played","id":2}));
        send(json!({"op":"draft","value":{"count":7,"recipe":{"prompt":"piano"}}}));
        drop(desktop);
        assert_eq!(lib.track(2)?.plays, 1);
        assert_eq!(lib.get::<Value>("draft")?.unwrap()["count"], 7);
        Ok(())
    }
}
