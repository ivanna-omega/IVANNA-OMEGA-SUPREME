from __future__ import annotations

import asyncio
import hashlib
import hmac
import os
import tempfile
import urllib.parse
import uuid
from contextlib import asynccontextmanager
from pathlib import Path
from typing import Any

import asyncpg
from fastapi import Depends, FastAPI, Header, HTTPException, Request
from fastapi.security import HTTPAuthorizationCredentials, HTTPBearer
from pydantic import BaseModel, Field

from .analyzer import inspect_audio_file
from .storage import ensure_bucket, make_s3_client, put_file
from .module_registry import module_manifest

DATABASE_URL = os.environ["DATABASE_URL"]
API_TOKEN = os.environ["SONIC_API_TOKEN"]
BUCKET = os.environ.get("S3_BUCKET", "ivanna-sonic")
MAX_UPLOAD_BYTES = int(os.environ.get("MAX_UPLOAD_BYTES", str(20 * 1024**3)))
TMP_DIR = Path(os.environ.get("SONIC_TMP_DIR", "/tmp/sonic-upload"))
TMP_DIR.mkdir(parents=True, exist_ok=True)

pool: asyncpg.Pool | None = None
s3 = make_s3_client()
bearer = HTTPBearer(auto_error=False)


@asynccontextmanager
async def lifespan(app: FastAPI):
    global pool
    pool = await asyncpg.create_pool(DATABASE_URL, min_size=1, max_size=10, command_timeout=60)
    schema_path = Path(__file__).resolve().parents[1] / "schema.sql"
    await pool.execute(schema_path.read_text(encoding="utf-8"))
    await asyncio.to_thread(ensure_bucket, s3, BUCKET)
    yield
    await pool.close()


app = FastAPI(title="IVANNA SONIC API", version="1.0.0", lifespan=lifespan)


def require_auth(credentials: HTTPAuthorizationCredentials | None = Depends(bearer)):
    if credentials is None or credentials.scheme.lower() != "bearer":
        raise HTTPException(status_code=401, detail="Bearer token required")
    if not hmac.compare_digest(credentials.credentials, API_TOKEN):
        raise HTTPException(status_code=403, detail="Invalid token")


def db() -> asyncpg.Pool:
    if pool is None:
        raise HTTPException(status_code=503, detail="database not ready")
    return pool


@app.get("/v1/modules", dependencies=[Depends(require_auth)])
async def list_modules():
    return {"schema": "ivanna.sonic.modules.v1", "modules": module_manifest()}


@app.get("/health")
async def health():
    if pool is None:
        raise HTTPException(status_code=503, detail="starting")
    await pool.fetchval("SELECT 1")
    return {"ok": True, "service": "ivanna-sonic-api", "version": "1.0.0"}


@app.post("/v1/tracks", dependencies=[Depends(require_auth)])
async def upload_track(request: Request, x_filename: str = Header(default="audio.wav")):
    """Recibe el cuerpo binario en streaming; X-Filename debe ir URL-encoded."""
    raw_name = urllib.parse.unquote(x_filename)
    filename = Path(raw_name.replace("\\", "/")).name
    suffix = Path(filename).suffix.lower()
    if suffix not in {".wav", ".flac"}:
        raise HTTPException(status_code=415, detail="only WAV/FLAC are accepted")

    digest = hashlib.sha256()
    total = 0
    tmp_path = None
    try:
        fd, tmp_path = tempfile.mkstemp(prefix="upload-", suffix=suffix, dir=TMP_DIR)
        with os.fdopen(fd, "wb") as out:
            async for chunk in request.stream():
                if not chunk:
                    continue
                total += len(chunk)
                if total > MAX_UPLOAD_BYTES:
                    raise HTTPException(status_code=413, detail="upload exceeds configured limit")
                digest.update(chunk)
                out.write(chunk)
            out.flush()
            os.fsync(out.fileno())
        if total == 0:
            raise HTTPException(status_code=400, detail="empty upload")

        sha = digest.hexdigest()
        try:
            meta = await asyncio.to_thread(inspect_audio_file, tmp_path)
        except Exception as exc:
            raise HTTPException(status_code=422, detail=f"invalid audio: {str(exc)[:300]}") from exc

        database = db()
        existing = await database.fetchrow("SELECT id FROM tracks WHERE sha256=$1", sha)
        if existing:
            track_id = existing["id"]
        else:
            track_id = uuid.uuid4()
            object_key = f"tracks/{sha[:2]}/{sha}/{filename}"
            await asyncio.to_thread(put_file, s3, BUCKET, object_key, tmp_path)
            await database.execute(
                """INSERT INTO tracks(id, sha256, filename, object_key, metadata)
                   VALUES($1,$2,$3,$4,$5::jsonb)
                   ON CONFLICT(sha256) DO NOTHING""",
                track_id, sha, filename, object_key, __import__("json").dumps(meta),
            )
            row = await database.fetchrow("SELECT id FROM tracks WHERE sha256=$1", sha)
            track_id = row["id"]

        job_id = uuid.uuid4()
        await database.execute(
            "INSERT INTO jobs(id, track_id, kind, status) VALUES($1,$2,'analyze','queued')",
            job_id, track_id,
        )
        return {"track_id": str(track_id), "job_id": str(job_id), "sha256": sha,
                "bytes_received": total, "source": meta, "status": "queued"}
    finally:
        if tmp_path:
            try:
                os.unlink(tmp_path)
            except FileNotFoundError:
                pass


@app.get("/v1/jobs/{job_id}", dependencies=[Depends(require_auth)])
async def get_job(job_id: uuid.UUID):
    row = await db().fetchrow(
        """SELECT j.id, j.track_id, j.kind, j.status, j.attempts, j.result,
                  j.error, j.created_at, j.updated_at
           FROM jobs j WHERE j.id=$1""", job_id)
    if not row:
        raise HTTPException(status_code=404, detail="job not found")
    result = dict(row)
    for key in ("id", "track_id"):
        result[key] = str(result[key])
    if isinstance(result.get("result"), str):
        try:
            result["result"] = __import__("json").loads(result["result"])
        except Exception:
            result["result"] = None
    return result


@app.get("/v1/tracks/{track_id}", dependencies=[Depends(require_auth)])
async def get_track(track_id: uuid.UUID):
    row = await db().fetchrow(
        "SELECT id, sha256, filename, metadata, created_at FROM tracks WHERE id=$1", track_id)
    if not row:
        raise HTTPException(status_code=404, detail="track not found")
    result = dict(row)
    result["id"] = str(result["id"])
    if isinstance(result.get("metadata"), str):
        result["metadata"] = __import__("json").loads(result["metadata"])
    return result


class ExperimentIn(BaseModel):
    name: str = Field(min_length=2, max_length=120)
    hypothesis: str = Field(min_length=10, max_length=4000)
    track_ids: list[uuid.UUID] = Field(default_factory=list, max_length=100)
    parameters: dict[str, Any] = Field(default_factory=dict)


@app.post("/v1/experiments", dependencies=[Depends(require_auth)])
async def create_experiment(body: ExperimentIn):
    """Registra un experimento reproducible; no entrena ni autopromueve modelos."""
    experiment_id = uuid.uuid4()
    await db().execute(
        """INSERT INTO experiments(id, name, hypothesis, track_ids, parameters, status)
           VALUES($1,$2,$3,$4,$5::jsonb,'registered')""",
        experiment_id, body.name, body.hypothesis, body.track_ids,
        __import__("json").dumps(body.parameters),
    )
    return {"id": str(experiment_id), "status": "registered",
            "note": "registered_only_no_training_or_auto_promotion"}
