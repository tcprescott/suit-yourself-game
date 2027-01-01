"""Writes window.DS_Store, which says how the disk image's window looks. Only needed to change it: pip install ds_store."""
from pathlib import Path

from ds_store import DSStore

with DSStore.open(str(Path(__file__).with_name("window.DS_Store")), "w+") as store:
    store["."]["bwsp"] = {"ShowStatusBar": False, "ShowToolbar": False, "ShowTabView": False, "ShowPathbar": False,
                          "ShowSidebar": False, "ContainerShowSidebar": False, "WindowBounds": "{{200, 200}, {560, 340}}"}
    store["."]["icvp"] = {"viewOptionsVersion": 1, "arrangeBy": "none", "iconSize": 128.0, "textSize": 13.0, "gridSpacing": 100.0,
                          "gridOffsetX": 0.0, "gridOffsetY": 0.0, "labelOnBottom": True, "showIconPreview": True,
                          "showItemInfo": False, "backgroundType": 0}
    store["."]["vSrn"] = ("long", 1)
    store["Suit Yourself.app"]["Iloc"] = (150, 150)
    store["Applications"]["Iloc"] = (410, 150)
