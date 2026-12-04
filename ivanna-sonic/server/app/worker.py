from __future__ import annotations

import asyncio
import json
import os
import socket
import tempfile
import traceback
import uuid
from pathlib import Path

import asyncpg

from .analyzer import analyze_audio
from .storage import get_file, make_s3_client
from .module_registry import module_manifest

DATABASE_URL = os.environ["DATABASE_URL"]
BUCKET = os.environ.get("S3_BUCKET", "ivanna-sonic")
POLL_SECONDS = float(os.environ.get("WORKER_POLL_SECONDS", "2"))
LEASE_SECONDS = int(os.environ.get("WORKER_LEASE_SECONDS", "900"))
WORKER_ID = f"{socket.gethostname()}-{uuid.uuid4().hex[:8]}"
s3 = make_s3_client()

CLAIM_SQL = """
WITH candidate AS (
  SELECT id FROM jobs
  WHERE attempts < max_attempts
    AND (status='queued' OR (status='running' AND locked_until < NOW()))
  ORDER BY created_at
  FOR UPDATE SKIP LOCKED
  LIMIT 1
)
UPDATE jobs AS j
SET status='running', worker_id=$1,
    locked_until=NOW() + ($2 * INTERVAL '1 second'),
    attempts=attempts+1, updated_at=NOW()
FROM candidate
WHERE j.id=candidate.id
RETURNING j.id, j.track_id, j.attempts;
"""


async def process_one(pool: asyncpg.Pool) -> bool:
    async with pool.acquire() as conn:
        async with conn.transaction():
            job = await conn.fetchrow(CLAIM_SQL, WORKER_ID, LEASE_SECONDS)
    if not job:
        return False

    job_id = job["id"]
    attempt = job["attempts"]
    try:
        track = await pool.fetchrow(
            "SELECT sha256, filename, object_key FROM tracks WHERE id=$1", job["track_id"])
        if not track:
            raise RuntimeError("track metadata not found")
        suffix = Path(track["filename"]).suffix or ".audio"
        with tempfile.TemporaryDirectory(prefix="ivanna-sonic-worker-") as tmp:
            local_path = str(Path(tmp) / ("source" + suffix))
            await asyncio.to_thread(get_file, s3, BUCKET, track["object_key"], local_path)
            result = await asyncio.to_thread(analyze_audio, local_path, track["sha256"])
            result["modules"] = module_manifest()

        await pool.execute(
            """UPDATE jobs SET status='done', result=$2::jsonb, error=NULL,
                      worker_id=NULL, locked_until=NULL, updated_at=NOW()
               WHERE id=$1 AND worker_id=$3""",
            job_id, json.dumps(result), WORKER_ID,
        )
    except Exception as exc:
        message = f"{type(exc).__name__}: {str(exc)}"[:1500]
        next_status = "failed" if attempt >= 3 else "queued"
        await pool.execute(
            """UPDATE jobs SET status=$2, error=$3, worker_id=NULL,
                      locked_until=NULL, updated_at=NOW()
               WHERE id=$1 AND worker_id=$4""",
            job_id, next_status, message, WORKER_ID,
        )
        print(f"job {job_id} failed on attempt {attempt}: {message}", flush=True)
    return True


async def main():
    pool = await asyncpg.create_pool(DATABASE_URL, min_size=1, max_size=3)
    print(f"IVANNA SONIC worker started: {WORKER_ID}", flush=True)
    try:
        while True:
            worked = await process_one(pool)
            if not worked:
                await asyncio.sleep(POLL_SECONDS)
    finally:
        await pool.close()


if __name__ == "__main__":
    asyncio.run(main())
