from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "server"))
from app.module_registry import module_manifest


def test_registry_has_twelve_unique_modules():
    modules = module_manifest()
    assert len(modules) == 12
    assert len({m["id"] for m in modules}) == 12


def test_unimplemented_models_are_not_advertised_as_active():
    modules = module_manifest()
    for module in modules:
        if module["status"] == "not_implemented":
            assert module["output"] is None
