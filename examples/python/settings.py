"""settings.py - the program's own dataclass is its contract, and one call
fills it (docs/Guide.md, "Python").

    SETTINGS_TOKEN=x python settings.py --server.port=7000
"""

from __future__ import annotations

import datetime
import sys
from dataclasses import dataclass, field
from typing import Annotated, Literal

import configforge as cf


@dataclass
class Server:
    host: str = "0.0.0.0"
    port: Annotated[int, cf.Range(1, 65535), cf.Doc("The port to listen on.")] = 8080
    timeout: datetime.timedelta = datetime.timedelta(seconds=30)


@dataclass
class Settings:
    token: Annotated[str, cf.Secret]  # no default: required
    server: Server = field(default_factory=Server)
    log: Literal["debug", "info", "warn"] = "info"
    workers: int | None = None


def main() -> int:
    try:
        settings = cf.load(Settings, app="settings")
    except cf.Error as e:
        print(e, file=sys.stderr)
        return 1
    print(settings)
    return 0


if __name__ == "__main__":
    sys.exit(main())
