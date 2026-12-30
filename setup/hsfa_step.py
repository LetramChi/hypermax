#!/usr/bin/env python3
"""Runs HSFA's builder and says how far it is, one line per step: "@left <seconds left> <seconds in all> <step>".

  python hsfa_step.py <HSFA folder> <arguments of hsfa_build.py...>
"""
import sys
from pathlib import Path

folder = Path(sys.argv[1]) / "scripts/construction"
sys.path.insert(0, str(folder))
import hsfa_build

total = 0


def progress(event, **info):
    global total
    if event == "plan":
        total = info["total"]
        print(f"@left {total:.0f} {total:.0f} start", flush=True)
    elif event == "etape":
        print(f"@left {info['reste']:.0f} {total:.0f} {info['nom']}", flush=True)


# Steps whose result this game does not use: the archives for FinalBurn Neo, and the graft without the MAX characters,
# which is made again from the beginning for the one with them.
NOT_NEEDED = {"decors", "greffe_hyperarcade", "paquet_upper", "paquet_hyper", "paquet_hyperarcade", "paquet_hyperarcademax", "flux",
              "max", "empreintes"}
every_step = hsfa_build.Construction.etapes


def needed_steps(self):
    return [(name, [d for d in needs if d not in NOT_NEEDED], *rest) for name, needs, *rest in every_step(self) if name not in NOT_NEEDED]


hsfa_build.Construction.etapes = needed_steps
hsfa_build.AVANCEMENT = progress
sys.argv = [str(folder / "hsfa_build.py")] + sys.argv[2:]
sys.exit(hsfa_build.main())
