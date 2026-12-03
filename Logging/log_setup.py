import logging
import logging.handlers
import os
import re

LOG_FORMAT = "%(asctime)s [%(levelname)s] %(name)s: %(message)s"
DATE_FORMAT = "%Y-%m-%d %H:%M:%S"

_REDACTED = "[REDACTED]"
_MIN_SECRET_LENGTH = 8
_TOKEN_RE = re.compile(r"[0-9]{6,}:[A-Za-z0-9_-]{30,}")
_secrets = []


def register_secret(secret):
    if secret and len(secret) >= _MIN_SECRET_LENGTH:
        _secrets.append(secret)


def redact(text):
    for secret in _secrets:
        text = text.replace(secret, _REDACTED)
    return _TOKEN_RE.sub(_REDACTED, text)


class _OneLineRedactingFormatter(logging.Formatter):
    def format(self, record):
        text = super().format(record)
        text = text.replace("\r", " ").replace("\n", " ")
        return redact(text)


def shutdown_logging():
    root = logging.getLogger()
    for handler in list(root.handlers):
        root.removeHandler(handler)
        handler.close()


def setup_logging(file_path=None, level="INFO", console=True,
                  max_bytes=1024 * 1024):
    shutdown_logging()
    root = logging.getLogger()
    root.setLevel(getattr(logging, str(level).upper(), logging.INFO))
    formatter = _OneLineRedactingFormatter(LOG_FORMAT, DATE_FORMAT)

    if file_path:
        folder = os.path.dirname(file_path)
        if folder:
            os.makedirs(folder, exist_ok=True)
        handler = logging.handlers.RotatingFileHandler(
            file_path, maxBytes=max_bytes, backupCount=1, encoding="utf-8")
        handler.setFormatter(formatter)
        root.addHandler(handler)

    if console or not root.handlers:
        stream = logging.StreamHandler()
        stream.setFormatter(formatter)
        root.addHandler(stream)
    return root
