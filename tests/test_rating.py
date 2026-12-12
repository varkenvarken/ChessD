import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
RATING_SCRIPT = ROOT / "scripts" / "rating.py"


def run_rating(*args):
    return subprocess.run(
        [sys.executable, str(RATING_SCRIPT), *args],
        capture_output=True,
        text=True,
        check=False,
    )


def main():
    defaults = run_rating()
    if (
        defaults.returncode != 0
        or "Score Ratio:   0.619" not in defaults.stdout
        or "95% CI:" not in defaults.stdout
    ):
        raise AssertionError(
            f"default rating run failed:\n{defaults.stdout}{defaults.stderr}"
        )

    custom_args = (
        "--wins", "3",
        "--losses", "1",
        "--draws", "2",
        "--opponent-elo", "1500",
    )
    custom = run_rating(*custom_args, "--z", "1.0")
    default_z = run_rating(*custom_args)
    if custom.returncode != 0 or "Score Ratio:   0.667" not in custom.stdout:
        raise AssertionError(
            f"custom rating run failed:\n{custom.stdout}{custom.stderr}"
        )
    if "Estimated Elo: 1620.4 (+120.4)" not in custom.stdout:
        raise AssertionError(f"opponent Elo was not applied:\n{custom.stdout}")
    if "68% CI:" not in custom.stdout:
        raise AssertionError(
            f"custom z-value was not reflected in the confidence label:\n"
            f"{custom.stdout}"
        )
    if default_z.returncode != 0:
        raise AssertionError(f"default z-value failed:\n{default_z.stderr}")
    if custom.stdout.splitlines()[-1] == default_z.stdout.splitlines()[-1]:
        raise AssertionError("custom z-value did not change the confidence interval")

    no_games = run_rating("--wins", "0", "--losses", "0", "--draws", "0")
    if no_games.returncode != 2 or "at least one game" not in no_games.stderr:
        raise AssertionError(f"zero-game input was not rejected:\n{no_games.stderr}")

    invalid_count = run_rating("--wins", "-1")
    if invalid_count.returncode != 2 or "non-negative integer" not in invalid_count.stderr:
        raise AssertionError(f"negative wins were not rejected:\n{invalid_count.stderr}")

    invalid_z = run_rating("--z", "0")
    if invalid_z.returncode != 2 or "positive finite number" not in invalid_z.stderr:
        raise AssertionError(f"invalid z-value was not rejected:\n{invalid_z.stderr}")

    print("rating CLI tests passed")


if __name__ == "__main__":
    main()
