from __future__ import annotations

import os
import time
from pathlib import Path
from typing import BinaryIO

import boto3
from botocore.client import Config


def make_s3_client():
    return boto3.client(
        "s3",
        endpoint_url=os.environ.get("S3_ENDPOINT", "http://minio:9000"),
        aws_access_key_id=os.environ.get("S3_ACCESS_KEY", "ivanna-sonic"),
        aws_secret_access_key=os.environ.get("S3_SECRET_KEY", "CHANGE_THIS_SECRET"),
        region_name=os.environ.get("S3_REGION", "us-east-1"),
        config=Config(signature_version="s3v4", s3={"addressing_style": "path"}),
    )


def ensure_bucket(client, bucket: str) -> None:
    last_error = None
    for attempt in range(30):
        try:
            client.head_bucket(Bucket=bucket)
            return
        except Exception as exc:
            last_error = exc
            try:
                client.create_bucket(Bucket=bucket)
                return
            except Exception as create_exc:
                last_error = create_exc
                time.sleep(min(2 + attempt, 10))
    raise RuntimeError(f"object storage not ready / bucket unavailable: {last_error}")


def put_file(client, bucket: str, key: str, path: str) -> None:
    from boto3.s3.transfer import TransferConfig

    cfg = TransferConfig(
        multipart_threshold=64 * 1024 * 1024,
        multipart_chunksize=32 * 1024 * 1024,
        max_concurrency=2,
        use_threads=True,
    )
    client.upload_file(path, bucket, key, Config=cfg)


def get_file(client, bucket: str, key: str, path: str) -> None:
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    client.download_file(bucket, key, path)
