use crate::{
    domain::{Job, Recipe, Track, now},
    library::{Library, store_new},
};
use anyhow::{Context, Result, ensure};
use rusqlite::{OptionalExtension, Row, TransactionBehavior::Immediate, params};
use serde_json::{Value, json};

const SELECT: &str = "SELECT id,recipe,state,created,started,finished,error,track,stage,progress,number,total,batch,playlist,
    state IN ('failed','canceled') AND EXISTS(SELECT 1 FROM cloud_requests WHERE job=jobs.id AND json_array_length(remote)>0),
    EXISTS(SELECT 1 FROM dj_sets d WHERE d.batch=jobs.batch)
    FROM jobs";

fn parse(row: &Row<'_>) -> rusqlite::Result<Job> {
    let raw: String = row.get(1)?;
    let recipe = serde_json::from_str(&raw).map_err(|e| {
        rusqlite::Error::FromSqlConversionFailure(1, rusqlite::types::Type::Text, Box::new(e))
    })?;
    Ok(Job {
        id: row.get(0)?,
        recipe,
        state: row.get(2)?,
        created: row.get(3)?,
        started: row.get(4)?,
        finished: row.get(5)?,
        error: row.get(6)?,
        track: row.get(7)?,
        stage: row.get(8)?,
        progress: row.get(9)?,
        number: row.get(10)?,
        total: row.get(11)?,
        batch: row.get(12)?,
        playlist: row.get(13)?,
        can_recover: row.get(14)?,
        dj_set: row.get(15)?,
        extra: None,
    })
}

#[derive(Debug, PartialEq, Eq)]
pub(crate) enum Claim {
    Idle,
    Release,
    LowMemory,
    Started(i64),
}

#[derive(Debug, PartialEq, Eq)]
pub(crate) enum Reopened {
    Idle,
    Following,
    Paused,
}

impl Library {
    pub fn enqueue(
        &mut self,
        recipe: Recipe,
        count: u32,
        playlist: Option<i64>,
        compare: &[String],
    ) -> Result<Vec<i64>> {
        self.enqueue_named(recipe, count, playlist, compare, &[])
    }

    pub fn enqueue_named(
        &mut self,
        recipe: Recipe,
        count: u32,
        playlist: Option<i64>,
        compare: &[String],
        titles: &[String],
    ) -> Result<Vec<i64>> {
        Ok(self
            .enqueue_batch(recipe, count, playlist, compare, titles, None)?
            .0)
    }

    pub fn enqueue_batch(
        &mut self,
        mut recipe: Recipe,
        count: u32,
        mut playlist: Option<i64>,
        compare: &[String],
        titles: &[String],
        plan: Option<&crate::batch::Plan>,
    ) -> Result<(Vec<i64>, Option<i64>)> {
        if let Some(plan) = plan {
            ensure!(
                titles.is_empty() && compare.is_empty(),
                "Choose either a song plan or model comparisons and variation titles."
            );
            plan.validate(&recipe, count)?;
        }
        if !titles.is_empty() {
            crate::titles::validate(titles, count as usize)?;
        }
        let cfg = self.config()?;
        cfg.require_enabled(&recipe.model)?;
        for id in compare {
            cfg.require_enabled(id)?;
        }
        let model_count = 1 + compare.len();
        ensure!(
            model_count <= crate::domain::MODELS.len()
                && (1..=100 / model_count as u32).contains(&count),
            "Choose 1 to 100 tracks per batch."
        );
        let cloud = crate::cloud::model(&recipe.model).is_some();
        ensure!(
            compare.is_empty()
                || (!cloud && compare.iter().all(|id| crate::cloud::model(id).is_none())),
            "Use local models for matched comparisons. Queue each cloud batch separately."
        );
        if !cloud && recipe.settings.is_none() {
            recipe.settings = Some(self.saved_tuning(&recipe.model)?);
        }
        if !cloud && recipe.bpm == 0 {
            recipe.bpm = crate::dj::prompt_tempo(&recipe.prompt).unwrap_or_default();
        }
        if let Some(change) = &recipe.change {
            let source = self.track(recipe.parent.context("Choose a source track.")?)?;
            ensure!(
                source.path.is_file() && !source.meta.trashed,
                "The source track is unavailable."
            );
            let window = change.window(source.duration, &recipe.model)?;
            for id in compare {
                change.window(source.duration, id)?;
            }
            recipe.seconds = window.length().round().min(600.) as u32;
            let mut tuning = recipe.tuning();
            tuning.thinking = false;
            recipe.settings = Some(tuning);
            if recipe.title.trim().is_empty() {
                let kind = match change {
                    crate::rework::Change::Extend { .. } | crate::rework::Change::Insert { .. } => {
                        "Extended"
                    }
                    crate::rework::Change::Replace { .. } => "Reworked",
                };
                recipe.title = format!(
                    "{} · {kind}",
                    source.meta.title.chars().take(150).collect::<String>()
                );
            }
            if recipe.genre.is_empty() {
                recipe.genre = source.meta.genre;
            }
        }
        recipe.validate()?;
        if let Some(reference) = &recipe.reference {
            let track = crate::audio::check_reference(reference)?;
            ensure!(
                !cloud || track.duration >= 3.0,
                "Lyria needs at least three seconds of instrumental audio."
            );
        }
        let reference_stamp = if cloud {
            crate::cloud::reference_stamp(&recipe)?
        } else {
            String::new()
        };
        let mut variants = vec![recipe.clone()];
        for name in compare {
            ensure!(
                !variants.iter().any(|r| r.model == *name),
                "Choose each model once."
            );
            let mut r = recipe.clone();
            r.model = name.clone();
            let mut settings = self.saved_tuning(name)?;
            if r.change.is_some() {
                settings.thinking = false
            }
            r.settings = Some(settings);
            r.validate()?;
            variants.push(r);
        }
        let total = count * model_count as u32;
        let tx = self.db.transaction_with_behavior(Immediate)?;
        if let Some(id) = recipe.parent {
            ensure!(
                tx.query_row(
                    "SELECT EXISTS(SELECT 1 FROM tracks WHERE id=?)",
                    [id],
                    |row| row.get::<_, bool>(0)
                )?,
                "The source track was removed. Unlink it before generating."
            );
        }
        if let Some(list) = playlist {
            crate::rules::manual(&tx, list)?;
            ensure!(
                tx.query_row(
                    "SELECT EXISTS(SELECT 1 FROM playlists WHERE id=?)",
                    [list],
                    |row| row.get::<_, bool>(0)
                )?,
                "That playlist no longer exists. Choose another destination."
            );
        } else if let Some(plan) = plan {
            tx.execute("INSERT INTO playlists(name) VALUES(?)", [plan.name.trim()])
                .context("A playlist with this name already exists. Choose a new name or select the existing playlist.")?;
            playlist = Some(tx.last_insert_rowid());
        }
        let position: i64 =
            tx.query_row("SELECT coalesce(max(position),0) FROM jobs", [], |r| {
                r.get(0)
            })?;
        let mut ids = vec![];
        let mut seeds = std::collections::BTreeSet::new();
        // Pick once, inside the batch transaction. All model comparisons,
        // retries, filenames and metadata refer to that same choice.
        let automatic = plan.is_none() && recipe.title.trim().is_empty() && titles.is_empty();
        let mut names = if automatic {
            crate::titles::Names::library(&tx)?
        } else {
            Default::default()
        };
        let mut matched = Vec::with_capacity(count as usize);
        for i in 0..count {
            let mut take = recipe.take(i, count)?;
            while !cloud && !recipe.same_seed && !seeds.insert(take.seed) {
                take = recipe.take(i, count)?;
            }
            if let Some(plan) = plan {
                plan.apply(&mut take, i as usize);
            } else if automatic || !titles.is_empty() {
                take.title = if automatic {
                    names.pick(&crate::titles::Source::song(&take))
                } else {
                    titles[i as usize].trim().to_owned()
                };
                if model_count > 1 && count > 1 {
                    take.title.push_str(&format!(" · {:02}", i + 1));
                }
            }
            matched.push(take);
        }
        let created = now();
        // Group by checkpoint to keep the model resident for consecutive takes.
        for variant in variants {
            for source in &matched {
                let mut take = source.clone();
                take.model = variant.model.clone();
                take.settings = variant.settings.clone();
                if model_count > 1 {
                    let model = take.model.to_uppercase().replace('-', " ");
                    let suffix = format!(" · {model}");
                    let title = take.display_title();
                    let tail = if count > 1 {
                        title.rfind(" · ").unwrap_or(title.len())
                    } else {
                        title.len()
                    };
                    let name = title[..tail]
                        .chars()
                        .take(180 - suffix.chars().count() - title[tail..].chars().count())
                        .collect::<String>();
                    take.title = format!("{name}{suffix}{}", &title[tail..]);
                }
                let number = ids.len() + 1;
                tx.execute("INSERT INTO jobs(recipe,created,number,total,batch,position,playlist) VALUES(?,?,?,?,?,?,?)",
                params![serde_json::to_string(&take)?,created,number,total,ids.first().unwrap_or(&0),position+number as i64,playlist])
                .context("Cannot save the batch. Check the destination playlist.")?;
                let id = tx.last_insert_rowid();
                if cloud {
                    tx.execute(
                        "INSERT INTO cloud_requests(job,reference_stamp) VALUES(?,?)",
                        params![id, reference_stamp],
                    )?;
                }
                if ids.is_empty() {
                    tx.execute("UPDATE jobs SET batch=id WHERE id=?", [id])?;
                }
                ids.push(id);
            }
        }
        tx.commit()?;
        Ok((ids, playlist))
    }

    pub fn jobs(&self) -> Result<Vec<Job>> {
        let mut stmt = self.db.prepare(&format!(
            "{SELECT} ORDER BY
           CASE state WHEN 'running' THEN 0 WHEN 'canceling' THEN 0 WHEN 'queued' THEN 1 ELSE 2 END,
           CASE WHEN state='queued' THEN position ELSE -finished END, id DESC"
        ))?;
        Ok(stmt
            .query_map([], parse)?
            .collect::<rusqlite::Result<Vec<_>>>()?)
    }
    pub fn batch_jobs(&self, batch: i64) -> Result<Vec<Job>> {
        let mut stmt = self
            .db
            .prepare(&format!("{SELECT} WHERE batch=? ORDER BY number"))?;
        Ok(stmt
            .query_map([batch], parse)?
            .collect::<rusqlite::Result<Vec<_>>>()?)
    }
    pub fn snapshot(&self) -> Result<Value> {
        let mut jobs = self.jobs()?;
        for job in jobs
            .iter_mut()
            .filter(|j| j.state == "failed" && j.stage == "shortSet")
        {
            job.extra = self.missing_audio(job.id)?;
        }
        Ok(
            json!({"jobs":jobs,"cover":self.cover_queue()?,"rates":crate::session::rates(&jobs),"paused":self.get::<bool>("paused")?.unwrap_or(false)}),
        )
    }
    pub fn job(&self, id: i64) -> Result<Job> {
        Ok(self
            .db
            .query_row(&format!("{SELECT} WHERE id=?1"), [id], parse)?)
    }
    #[cfg(test)]
    pub fn claim(&mut self) -> Result<Option<Job>> {
        match self.claim_next(u64::MAX, None)? {
            Claim::Started(id) => Ok(Some(self.job(id)?)),
            Claim::Idle => Ok(None),
            Claim::LowMemory | Claim::Release => unreachable!(),
        }
    }

    pub(crate) fn claim_next(&mut self, local_room: u64, prepared: Option<&str>) -> Result<Claim> {
        let tx = self.db.transaction_with_behavior(Immediate)?;
        // A missing input blocks its master, even if the queue was reordered.
        // This is a dependency, not another failed render for auto-pause.
        tx.execute(
            "UPDATE jobs SET state='failed',stage='needsTracks',finished=?,
            error='Retry the failed or canceled tracks. The DJ mix will resume automatically.'
            WHERE state='queued' AND id IN (SELECT mix_job FROM dj_sets d
                WHERE EXISTS(SELECT 1 FROM jobs j WHERE j.batch=d.batch AND j.id<>d.mix_job
                             AND j.state IN ('failed','canceled')))",
            [now()],
        )?;
        let next: Option<(i64, String)> = tx
            .query_row(
                "SELECT id,coalesce(json_extract(recipe,'$.model'),'') FROM jobs WHERE state='queued'
                AND NOT EXISTS (SELECT 1 FROM dj_sets d JOIN jobs part ON part.batch=d.batch
                    WHERE d.mix_job=jobs.id AND part.id<>d.mix_job AND part.state<>'complete')
                AND NOT EXISTS (SELECT 1 FROM settings WHERE key='paused' AND value='true')
                AND NOT EXISTS (SELECT 1 FROM jobs WHERE state IN ('running','canceling'))
                ORDER BY position,id LIMIT 1",
                [],
                |r| Ok((r.get(0)?, r.get(1)?)),
            )
            .optional()?;
        // Decide on the same row we would claim, under the same transaction.
        // A blocked local take keeps its position, seed and original timestamps.
        let claim = if let Some((id, model)) = next {
            // Make the caller release the old worker outside the transaction.
            // It will measure memory and read the head of the queue again.
            if prepared.is_some_and(|old| old != model) {
                tx.commit()?;
                return Ok(Claim::Release);
            }
            // A reusable worker already owns its weights. Single-take engines
            // still have stages to load even after a successful Prepare.
            let loads_weights = prepared.is_none() || crate::models::single_take(&model);
            if model != crate::dj::MIX
                && crate::cloud::model(&model).is_none()
                && (local_room == 0
                    || (loads_weights && local_room < crate::models::staging_bytes(&model)))
            {
                tx.execute(
                    "INSERT INTO settings(key,value) VALUES('paused','true')
                    ON CONFLICT(key) DO UPDATE SET value='true'",
                    [],
                )?;
                tx.commit()?;
                return Ok(Claim::LowMemory);
            }
            tx.execute(
                "UPDATE jobs SET state='running',started=?,
                    stage=CASE WHEN id IN (SELECT mix_job FROM dj_sets) THEN 'levels' ELSE 'loading' END WHERE id=?",
                params![now(), id],
            )?;
            Claim::Started(id)
        } else {
            Claim::Idle
        };
        tx.commit()?;
        Ok(claim)
    }

    // A GPU can disappear or lose its free memory after submission. Leave
    // the take in place and do not undo a concurrent Stop or Cancel.
    pub(crate) fn pause_blocked(&mut self, id: i64) -> Result<bool> {
        let tx = self.db.transaction_with_behavior(Immediate)?;
        let waiting = tx.execute(
            "UPDATE jobs SET state='queued',started=0,stage='',progress=0
             WHERE id=?1 AND state='running'",
            [id],
        )? == 1;
        if waiting {
            tx.execute(
                "INSERT INTO settings(key,value) VALUES('paused','true')
                 ON CONFLICT(key) DO UPDATE SET value='true'",
                [],
            )?;
        }
        tx.commit()?;
        Ok(waiting)
    }

    // Opening the desktop is never a request to generate. Only the owner of
    // render.lock can distinguish an interrupted take from a live CLI worker.
    pub(crate) fn reopen_queue(&mut self) -> Result<Reopened> {
        let pending: bool = self.db.query_row(
            "SELECT EXISTS(SELECT 1 FROM jobs WHERE state IN ('queued','running','canceling'))
                OR EXISTS(SELECT 1 FROM cover_queue)",
            [],
            |r| r.get(0),
        )?;
        if !pending {
            return Ok(Reopened::Idle);
        }
        let Some(_lock) = crate::local::gpu_lock(self)? else {
            return Ok(Reopened::Following);
        };
        let tx = self.db.transaction_with_behavior(Immediate)?;
        Self::recover(&tx)?;
        tx.execute(
            "UPDATE cover_queue SET stage='queued',progress=0 WHERE stage<>'queued' OR progress<>0",
            [],
        )?;
        let paused = tx.execute(
            "INSERT INTO settings(key,value) SELECT 'paused','true'
             WHERE EXISTS(SELECT 1 FROM jobs WHERE state='queued') OR EXISTS(SELECT 1 FROM cover_queue)
             ON CONFLICT(key) DO UPDATE SET value='true' WHERE settings.value<>'true'",
            [],
        )? > 0;
        tx.commit()?;
        Ok(if paused {
            Reopened::Paused
        } else {
            Reopened::Idle
        })
    }
    pub fn recover_jobs(&self) -> Result<usize> {
        Self::recover(&self.db)
    }
    fn recover(db: &rusqlite::Connection) -> Result<usize> {
        Ok(db.execute("UPDATE jobs SET
          error=CASE WHEN state='running' THEN 'Generation was interrupted. Retry to use the same settings.' ELSE '' END,
          state=CASE WHEN state='running' THEN 'failed' ELSE 'canceled' END,finished=? WHERE state IN ('running','canceling')",[now()])?)
    }
    pub fn cancel_job(&self, id: i64) -> Result<()> {
        let n=self.db.execute("UPDATE jobs SET state=CASE WHEN state='queued' THEN 'canceled' ELSE 'canceling' END,
               finished=CASE WHEN state='queued' THEN ?2 ELSE 0 END WHERE id=?1 AND state IN ('running','queued')",params![id,now()])?;
        ensure!(n > 0, "This job already ended.");
        Ok(())
    }
    pub fn cancel_waiting(&self, batch: Option<i64>) -> Result<usize> {
        Ok(self.db.execute("UPDATE jobs SET state='canceled',finished=?1 WHERE state='queued' AND (?2 IS NULL OR batch=?2)",params![now(),batch])?)
    }
    pub fn retry(&self, id: i64, recover_only: bool) -> Result<()> {
        let job = self.job(id)?;
        if job.recipe.model != crate::dj::MIX {
            self.config()?.require_enabled(&job.recipe.model)?;
        }
        ensure!(
            job.stage != "needsTracks",
            "Retry the failed or canceled tracks first."
        );
        let tx = self.db.unchecked_transaction()?;
        // Recheck in the same UPDATE. A stale recovery dialog must never
        // authorize a new submission if another window cleared the saved ID.
        let n = tx.execute(
            "UPDATE jobs SET state='queued',stage='',progress=0,error='',started=0,finished=0,
             position=(SELECT max(position)+1 FROM jobs) WHERE id=?1 AND state IN ('failed','canceled')
             AND (NOT ?2 OR EXISTS(SELECT 1 FROM cloud_requests WHERE job=?1 AND json_array_length(remote)>0))",
            params![id, recover_only],
        )?;
        if recover_only {
            ensure!(
                n == 1,
                "No saved cloud result is available. No new request was made."
            );
        }
        ensure!(n == 1, "Only failed or canceled jobs can be retried.");
        tx.execute("UPDATE jobs SET state='queued',stage='',error='',finished=0,
                    position=(SELECT max(position)+1 FROM jobs) WHERE batch=?1 AND stage='needsTracks'
                    AND NOT EXISTS(SELECT 1 FROM jobs j WHERE j.batch=?1 AND j.id<>jobs.id
                                   AND j.state IN ('failed','canceled'))",[job.batch])?;
        tx.commit()?;
        Ok(())
    }
    pub fn move_next(&self, id: i64) -> Result<()> {
        let n=self.db.execute("UPDATE jobs SET position=(SELECT min(position)-1 FROM jobs WHERE state='queued') WHERE id=?1 AND state='queued'",[id])?;
        ensure!(n == 1, "Only waiting jobs can change position.");
        Ok(())
    }
    pub fn progress(&self, id: i64, stage: &str, value: f32) -> Result<bool> {
        let n = self.db.execute(
            "UPDATE jobs SET stage=?,progress=max(progress,?) WHERE id=? AND state='running'",
            params![stage, value, id],
        )?;
        Ok(n == 1)
    }
    pub fn running(&self, id: i64) -> Result<bool> {
        Ok(self
            .db
            .query_row("SELECT state='running' FROM jobs WHERE id=?", [id], |row| {
                row.get(0)
            })?)
    }
    pub fn finish_track(&mut self, id: i64, track: &Track) -> Result<i64> {
        let tx = self.db.transaction_with_behavior(Immediate)?;
        let track_id =
            store_new(&tx, track)?.context("That take already exists in your library.")?;
        let n = tx.execute(
            "UPDATE jobs SET state='complete',stage='ready',progress=1,track=?,finished=?
                   WHERE id=? AND state IN ('running','canceling')",
            params![track_id, now(), id],
        )?;
        ensure!(n == 1, "Unknown generation.");
        if track.source == "generated"
            && track.recipe.change.is_none()
            && track.meta.artwork.is_empty()
        {
            tx.execute(
                "INSERT INTO cover_queue(track, model, cover)
                SELECT ?1,json_extract(value,'$.model'),?2 FROM settings
                WHERE key='cover.defaults' AND json_extract(value,'$.automatic')=1
                AND json_extract(value,'$.model') IS NOT NULL",
                params![track_id, track.meta.cover],
            )?;
        }
        if !crate::dj::finish(&tx, id, track_id)? {
            tx.execute("INSERT INTO members(playlist,track,position)
            SELECT playlist,?2,coalesce((SELECT max(position)+1 FROM members WHERE playlist=jobs.playlist),1)
            FROM jobs WHERE id=?1 AND playlist IS NOT NULL", params![id,track_id])?;
        }
        tx.commit()?;
        Ok(track_id)
    }
    pub fn failed(&self, id: i64, error: &str) -> Result<()> {
        self.db.execute("UPDATE jobs SET error=CASE WHEN state='canceling' THEN '' ELSE ? END,
            state=CASE WHEN state='canceling' THEN 'canceled' ELSE 'failed' END,finished=? WHERE id=? AND state IN ('running','canceling')",
            params![error,now(),id])?;
        Ok(())
    }
    pub fn clear_history(&self) -> Result<()> {
        Self::prune_jobs(&self.db)?;
        Ok(())
    }
    pub(crate) fn prune_jobs(db: &rusqlite::Connection) -> Result<usize> {
        Ok(db.execute(
            "DELETE FROM jobs WHERE state IN ('failed','canceled','complete')
            AND batch NOT IN (SELECT d.batch FROM dj_sets d JOIN jobs j ON j.batch=d.batch
                              WHERE j.state IN ('queued','running','canceling'))",
            [],
        )?)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::tuning::Tuning;
    #[test]
    fn tempo_and_genre_in_local_prompts() -> Result<()> {
        let folder = tempfile::tempdir()?;
        let mut lib = Library::open(folder.path())?;
        let mut recipe = Recipe {
            model: "minimax-gguf".into(),
            prompt: "EDM, melodic progressive house, trance, 132 BPM, 909 drum machine".into(),
            genre: "Progressive House".into(),
            ..Default::default()
        };
        let ids = lib.enqueue(
            recipe.clone(),
            1,
            None,
            &["gguf-turbo".into(), "gguf-sft".into()],
        )?;
        for id in ids {
            let queued = lib.job(id)?.recipe;
            assert_eq!(queued.caption(), recipe.prompt);
            assert_eq!(queued.bpm, 132);
        }
        assert_eq!(crate::dj::prompt_tempo("909 kick, 124bpm"), Some(124));
        assert_eq!(crate::dj::prompt_tempo("909 kick"), None);
        assert_eq!(crate::dj::prompt_tempo("124 BPM to 132 BPM"), None);
        assert_eq!(crate::dj::prompt_tempo("118–124 BPM"), None);
        assert_eq!(crate::dj::prompt_tempo("Build from 115 to 122 bpm"), None);
        assert_eq!(crate::dj::prompt_tempo("House - 122 BPM"), Some(122));
        recipe.genre = "Rap".into();
        recipe.prompt = "Trap beats".into();
        assert_eq!(recipe.caption(), "Rap, Trap beats");
        Ok(())
    }
    #[test]
    fn fixed_and_random_seeds_survive_queueing_and_prompt_reuse() -> Result<()> {
        let folder = tempfile::tempdir()?;
        let mut lib = Library::open(folder.path())?;
        let mut r = Recipe {
            model: "flash".into(),
            prompt: "Night at the coast".into(),
            seconds: 30,
            seed: Some(0),
            same_seed: true,
            ..Default::default()
        };
        let jobs = lib.enqueue(r.clone(), 4, None, &[])?;
        for id in jobs {
            assert_eq!(lib.job(id)?.recipe.seed, Some(0));
        }
        lib.save_preset("Coast", &r)?;
        let presets = lib.presets()?;
        assert!(presets[0].recipe.same_seed);
        r.same_seed = false;
        r.seed = None;
        let jobs = lib.enqueue(r, 8, None, &[])?;
        let mut seen = std::collections::HashSet::new();
        for id in jobs {
            assert!(seen.insert(lib.job(id)?.recipe.seed.unwrap()));
        }
        Ok(())
    }
    #[test]
    fn model_comparisons_are_atomic_and_batch_links_survive_clear() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut db = Library::open(dir.path())?;
        let parent = db
            .add_track(&Track {
                path: "original.flac".into(),
                ..Default::default()
            })?
            .unwrap();
        let r = Recipe {
            prompt: "soft piano".into(),
            parent: Some(parent),
            seed: Some(44),
            ..Default::default()
        };
        let models = ["turbo".into(), "xl-sft".into()];
        assert!(db.enqueue(r.clone(), 1, None, &["flash".into()]).is_err());
        assert!(db.enqueue(r.clone(), 34, None, &models).is_err());
        assert!(
            db.enqueue(r.clone(), 1, None, &["turbo".into(), "missing".into()])
                .is_err()
        );
        assert!(
            db.enqueue(
                Recipe {
                    parent: Some(999),
                    ..r.clone()
                },
                1,
                None,
                &models
            )
            .is_err()
        );
        assert!(db.jobs()?.is_empty());
        let ids = db.enqueue(r, 2, None, &models)?;
        assert_eq!(ids.len(), 6);
        let mut tracks = vec![];
        for i in 0..6 {
            let job = db.claim()?.unwrap();
            assert_eq!(job.batch, ids[0]);
            assert_eq!(job.number, i + 1);
            assert_eq!(job.recipe.parent, Some(parent));
            assert_eq!(job.recipe.seed, Some(44 + i % 2));
            assert_eq!(job.recipe.tuning().steps, [16, 8, 50][(i / 2) as usize]);
            assert_eq!(
                job.recipe.model,
                ["flash", "turbo", "xl-sft"][(i / 2) as usize]
            );
            assert!(
                job.recipe
                    .title
                    .ends_with(if i % 2 == 0 { "01" } else { "02" })
            );
            tracks.push(db.finish_track(
                job.id,
                &Track {
                    path: format!("take-{i}.flac").into(),
                    recipe: job.recipe,
                    ..Default::default()
                },
            )?);
        }
        db.clear_history()?;
        drop(db);
        let db = Library::open(dir.path())?;
        assert!(db.jobs()?.is_empty());
        let t = db.track(tracks[4])?;
        assert_eq!((t.batch, t.take, t.total), (ids[0], 5, 6));
        assert_eq!(t.recipe.parent, Some(parent));
        Ok(())
    }

    #[test]
    fn reopening_an_idle_batch_and_unfinished_cover_never_starts_work() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        assert_eq!(lib.reopen_queue()?, Reopened::Idle);
        assert_eq!(lib.get::<bool>("paused")?, None);
        let ids = lib.enqueue(
            Recipe {
                prompt: "Soft strings".into(),
                ..Recipe::default()
            },
            2,
            None,
            &[],
        )?;
        lib.db.execute_batch(
            "INSERT INTO tracks(path,added,document) VALUES('sample.flac',1,'{}');
             INSERT INTO cover_queue(track,model,cover,stage,progress) VALUES(last_insert_rowid(),'flux',1,'drawing',0.5);"
        )?;
        assert_eq!(lib.reopen_queue()?, Reopened::Paused);
        assert_eq!(lib.reopen_queue()?, Reopened::Idle);
        assert_eq!(lib.claim_next(u64::MAX, None)?, Claim::Idle);
        assert_eq!(lib.cover_queue()?["stage"], "queued");
        assert_eq!(lib.cover_queue()?["progress"], 0.);
        for id in ids {
            assert_eq!(lib.job(id)?.started, 0);
        }
        Ok(())
    }

    #[test]
    fn a_device_failure_after_claim_does_not_consume_or_revive_a_take() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let ids = lib.enqueue(
            Recipe {
                model: "sa3-small".into(),
                prompt: "Soft strings".into(),
                seed: Some(42),
                ..Recipe::default()
            },
            2,
            None,
            &[],
        )?;
        let before = lib.snapshot()?;
        let first = lib.claim()?.context("first take")?;
        assert!(lib.progress(first.id, "loading", 0.01)?);
        assert!(lib.pause_blocked(first.id)?);
        assert_eq!(lib.snapshot()?["jobs"], before["jobs"]);
        assert_eq!(lib.get::<bool>("paused")?, Some(true));
        lib.set("paused", &false)?;
        assert_eq!(lib.claim_next(u64::MAX, None)?, Claim::Started(ids[0]));
        lib.cancel_job(ids[0])?;
        assert!(!lib.pause_blocked(ids[0])?);
        assert_eq!(lib.job(ids[0])?.state, "canceling");
        assert_eq!(lib.get::<bool>("paused")?, Some(false));
        Ok(())
    }

    #[test]
    fn memory_pause_preserves_the_entire_waiting_batch() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let ids = lib.enqueue(
            Recipe {
                model: "minimax-gguf".into(),
                prompt: "Soft strings".into(),
                seed: Some(42),
                ..Recipe::default()
            },
            23,
            None,
            &[],
        )?;
        let before = lib.snapshot()?;
        let required = crate::models::staging_bytes("minimax-gguf");
        assert!(required > crate::models::staging_bytes("sa3-small"));
        assert_eq!(lib.claim_next(0, Some("flash"))?, Claim::Release);
        assert_ne!(lib.get::<bool>("paused")?, Some(true));
        assert_eq!(lib.snapshot()?["jobs"], before["jobs"]);
        assert_eq!(
            lib.claim_next(required - 1, Some("minimax-gguf"))?,
            Claim::LowMemory
        );
        assert_eq!(lib.get::<bool>("paused")?, Some(true));
        assert_eq!(lib.snapshot()?["jobs"], before["jobs"]);
        assert_eq!(lib.claim_next(required, None)?, Claim::Idle);
        lib.set("paused", &false)?;
        assert_eq!(lib.claim_next(required, None)?, Claim::Started(ids[0]));
        assert_eq!(lib.claim_next(required, None)?, Claim::Idle);
        assert_eq!(lib.job(ids[1])?.started, 0);
        Ok(())
    }

    #[test]
    fn a_warm_worker_can_be_reused_or_released_before_claim() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let ids = lib.enqueue(
            Recipe {
                model: "flash".into(),
                prompt: "Soft strings".into(),
                ..Recipe::default()
            },
            1,
            None,
            &[],
        )?;
        let required = crate::models::staging_bytes("flash");
        assert!(required > 1);
        assert_eq!(lib.claim_next(0, Some("sft"))?, Claim::Release);
        assert_eq!(lib.job(ids[0])?.started, 0);
        assert_eq!(
            lib.claim_next(required - 1, Some("flash"))?,
            Claim::Started(ids[0])
        );
        Ok(())
    }

    #[test]
    fn pressure_does_not_block_a_cloud_take() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let ids = lib.enqueue(
            Recipe {
                model: crate::cloud::MODELS[0].id.into(),
                prompt: "Soft strings".into(),
                ..Recipe::default()
            },
            1,
            None,
            &[],
        )?;
        // Only claim the row. Never contact a provider.
        assert_eq!(lib.claim_next(0, None)?, Claim::Started(ids[0]));
        assert_ne!(lib.get::<bool>("paused")?, Some(true));
        Ok(())
    }

    #[test]
    fn queue_is_serial_persistent_and_editable() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let list = lib.playlist(None, "Rough mixes", &[])?;
        let r = Recipe {
            model: "turbo".into(),
            seed: Some(0),
            prompt: "Strings".into(),
            ..Recipe::default()
        };
        let ids = lib.enqueue(r, 3, Some(list), &[])?;
        let mut t = Tuning::defaults("turbo");
        t.steps = 17;
        lib.set_tuning("turbo", &t)?;
        let first = lib.claim()?.unwrap();
        assert_eq!(first.id, ids[0]);
        assert_eq!(first.recipe.tuning().steps, 8);
        assert!(lib.claim()?.is_none());
        lib.set("paused", &true)?;
        let tid = lib.finish_track(
            first.id,
            &Track {
                path: "song.flac".into(),
                ..Track::default()
            },
        )?;
        assert_eq!(lib.playlists()?[0].members, [tid]);
        assert!(lib.claim()?.is_none());
        drop(lib);
        let mut lib = Library::open(dir.path())?;
        assert!(lib.claim()?.is_none());
        lib.set("paused", &false)?;
        lib.move_next(ids[2])?;
        assert_eq!(lib.claim()?.unwrap().recipe.seed, Some(2));
        lib.cancel_job(ids[2])?;
        assert!(!lib.running(ids[2])?);
        assert!(lib.claim()?.is_none());
        lib.failed(ids[2], "interrupt")?;
        assert_eq!(lib.job(ids[2])?.state, "canceled");
        lib.retry(ids[2], false)?;
        assert_eq!(lib.claim()?.unwrap().recipe.seed, Some(1));
        lib.recover_jobs()?;
        assert_eq!(lib.job(ids[1])?.state, "failed");
        assert_eq!(lib.claim()?.unwrap().recipe.seed, Some(2));
        Ok(())
    }
    #[test]
    fn invalid_batch_never_enqueues_partial_work() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let r = Recipe {
            prompt: "Groove".into(),
            ..Default::default()
        };
        assert!(lib.enqueue(r.clone(), 0, None, &[]).is_err());
        assert!(lib.enqueue(r.clone(), 3, Some(42), &[]).is_err());
        assert!(lib.jobs()?.is_empty());
        lib.enqueue(r, 100, None, &[])?;
        assert_eq!(lib.jobs()?.len(), 100);
        assert_eq!(lib.cancel_waiting(None)?, 100);
        assert!(lib.claim()?.is_none());
        Ok(())
    }
}
