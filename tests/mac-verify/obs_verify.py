#!/usr/bin/env python3
"""Drive a running OBS 33 through obs-websocket v5 to verify the
privacy-mosaic-spike filter: recognition, apply, property change, disable,
remove. Saves OBS-rendered screenshots and prints a JSON summary.

usage: OBSWS_PASSWORD=... obs_verify.py ws://127.0.0.1:4455 <testcard path on OBS host> <outdir>
The password is read from the environment and never printed.
"""
import asyncio, base64, hashlib, io, json, os, sys, time
import websockets
from PIL import Image, ImageChops

FILTER_KIND = "privacy_mosaic_spike_filter"
COLLECTION = f"PrivacyMosaicVerify-{int(time.time())}"
SCENE = "MosaicTest"
INPUT = "TestCard"
FILTER = "Privacy Mosaic"
WINCAP = "OBSWindowCapture"


class Obs:
    def __init__(self, ws):
        self.ws, self.n = ws, 0

    @classmethod
    async def connect(cls, url, password):
        ws = await websockets.connect(url, max_size=64 * 1024 * 1024)
        hello = json.loads(await ws.recv())["d"]
        ident = {"rpcVersion": 1}
        auth = hello.get("authentication")
        if auth:
            secret = base64.b64encode(hashlib.sha256((password + auth["salt"]).encode()).digest()).decode()
            ident["authentication"] = base64.b64encode(
                hashlib.sha256((secret + auth["challenge"]).encode()).digest()).decode()
        await ws.send(json.dumps({"op": 1, "d": ident}))
        ok = json.loads(await ws.recv())
        assert ok["op"] == 2, ok
        return cls(ws), hello

    async def req(self, rtype, data=None, check=True):
        self.n += 1
        rid = str(self.n)
        await self.ws.send(json.dumps({"op": 6, "d": {"requestType": rtype, "requestId": rid, "requestData": data or {}}}))
        while True:
            m = json.loads(await self.ws.recv())
            if m["op"] == 7 and m["d"]["requestId"] == rid:
                st = m["d"]["requestStatus"]
                if check and not st["result"]:
                    raise RuntimeError(f"{rtype} failed: {st}")
                return m["d"].get("responseData", {}), st

    async def winshot(self, path):
        """Real on-screen capture of the OBS main window only (ScreenCaptureKit window mode)."""
        if not getattr(self, "win_ready", False):
            return None
        await asyncio.sleep(0.8)
        r, _ = await self.req("GetSourceScreenshot", {"sourceName": WINCAP, "imageFormat": "png"})
        img = Image.open(io.BytesIO(base64.b64decode(r["imageData"].split(",", 1)[1]))).convert("RGB")
        img.save(path)
        return img.size

    async def setup_wincap(self):
        await self.req("CreateScene", {"sceneName": "WindowCapScene"})
        await self.req("CreateInput", {"sceneName": "WindowCapScene", "inputName": WINCAP, "inputKind": "screen_capture",
                                       "inputSettings": {"type": 1, "show_cursor": False}, "sceneItemEnabled": True})
        await asyncio.sleep(1)
        items, _ = await self.req("GetInputPropertiesListPropertyItems", {"inputName": WINCAP, "propertyName": "window"})
        cands = [i for i in items["propertyItems"] if "OBS" in i["itemName"] and "33.0" in i["itemName"]]
        self.win_items = [i["itemName"] for i in items["propertyItems"] if "OBS" in i["itemName"]]
        if not cands:
            return False
        await self.req("SetInputSettings", {"inputName": WINCAP, "inputSettings": {"window": cands[0]["itemValue"]}})
        # The capture source only streams while shown: studio mode with the test scene
        # in preview and the window capture in program (local only, nothing is streamed).
        await self.req("SetStudioModeEnabled", {"studioModeEnabled": True})
        await asyncio.sleep(1)
        await self.req("SetCurrentPreviewScene", {"sceneName": SCENE})
        await self.req("SetCurrentProgramScene", {"sceneName": "WindowCapScene"})
        await asyncio.sleep(2.5)
        self.win_ready = True
        return cands[0]["itemName"]

    async def shot(self):
        r, _ = await self.req("GetSourceScreenshot", {"sourceName": SCENE, "imageFormat": "png",
                                                       "imageWidth": 1920, "imageHeight": 1080})
        b64 = r["imageData"].split(",", 1)[1]
        return Image.open(io.BytesIO(base64.b64decode(b64))).convert("RGB")


def diffbox(a, b, thresh=8):
    d = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > thresh else 0)
    return d.getbbox()


def inside_outside(img, ref, rect):
    """Return (changed fraction inside rect, max abs diff outside rect)."""
    x, y, w, h = rect
    d = ImageChops.difference(img, ref).convert("L")
    inner = d.crop((x, y, x + w, y + h))
    hist = inner.histogram()
    changed = sum(hist[9:]) / max(1, w * h)
    mask = Image.new("L", d.size, 255)
    mask.paste(0, (x, y, x + w, y + h))
    outside = Image.composite(d, Image.new("L", d.size, 0), mask)
    return round(changed, 4), outside.getextrema()[1]


async def wait_change(obs, prev, timeout=3.0):
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout:
        img = await obs.shot()
        if diffbox(img, prev):
            return img, round((time.monotonic() - t0) * 1000)
    return await obs.shot(), None


async def main():
    url, card, out = sys.argv[1], sys.argv[2], sys.argv[3]
    os.makedirs(out, exist_ok=True)
    obs, hello = await Obs.connect(url, os.environ["OBSWS_PASSWORD"])
    res = {"obsWebSocketVersion": hello.get("obsWebSocketVersion")}
    v, _ = await obs.req("GetVersion")
    res.update({k: v[k] for k in ("obsVersion", "platform", "platformDescription", "obsWebSocketVersion")})
    kinds, _ = await obs.req("GetSourceFilterKindList")
    res["a_filter_kind_registered"] = FILTER_KIND in kinds["sourceFilterKinds"]

    cols, _ = await obs.req("GetSceneCollectionList")
    res["original_collection"] = cols["currentSceneCollectionName"]
    if COLLECTION not in cols["sceneCollections"]:
        await obs.req("CreateSceneCollection", {"sceneCollectionName": COLLECTION})
    else:
        await obs.req("SetCurrentSceneCollection", {"sceneCollectionName": COLLECTION})
    await asyncio.sleep(2)
    await obs.req("CreateScene", {"sceneName": SCENE})
    await obs.req("SetCurrentProgramScene", {"sceneName": SCENE})
    await obs.req("CreateInput", {"sceneName": SCENE, "inputName": INPUT, "inputKind": "image_source",
                                  "inputSettings": {"file": card}, "sceneItemEnabled": True})
    await asyncio.sleep(1.5)
    res["window_capture"] = await obs.setup_wincap()
    res["window_candidates"] = obs.win_items
    before = await obs.shot()
    before.save(f"{out}/mac-01-before.png")
    await obs.winshot(f"{out}/mac-01w-before-window.png")

    r1 = {"rect_x": 560, "rect_y": 160, "rect_w": 640, "rect_h": 360, "cell_size": 32}
    await obs.req("CreateSourceFilter", {"sourceName": INPUT, "filterName": FILTER,
                                         "filterKind": FILTER_KIND, "filterSettings": r1})
    applied, ms = await wait_change(obs, before)
    applied.save(f"{out}/mac-02-applied.png")
    await obs.winshot(f"{out}/mac-02w-applied-window.png")
    res["b_applied"] = {"settings": r1, "first_change_ms": ms, "diff_bbox": diffbox(applied, before),
                        "inside_changed_frac_and_outside_maxdiff": inside_outside(applied, before, (560, 160, 640, 360))}

    r2 = {"rect_x": 200, "rect_y": 560, "rect_w": 800, "rect_h": 240, "cell_size": 12}
    await obs.req("SetSourceFilterSettings", {"sourceName": INPUT, "filterName": FILTER, "filterSettings": r2})
    changed, ms = await wait_change(obs, applied)
    changed.save(f"{out}/mac-03-props-changed.png")
    await obs.winshot(f"{out}/mac-03w-props-changed-window.png")
    res["c_props_changed"] = {"settings": r2, "first_change_ms": ms, "diff_vs_before_bbox": diffbox(changed, before),
                              "inside_changed_frac_and_outside_maxdiff": inside_outside(changed, before, (200, 560, 800, 240))}

    r3 = dict(r2, cell_size=64)
    await obs.req("SetSourceFilterSettings", {"sourceName": INPUT, "filterName": FILTER, "filterSettings": r3})
    coarse, ms = await wait_change(obs, changed)
    coarse.save(f"{out}/mac-04-cell64.png")
    res["c_cell_changed"] = {"settings": r3, "first_change_ms": ms, "diff_vs_before_bbox": diffbox(coarse, before)}

    await obs.req("SetSourceFilterEnabled", {"sourceName": INPUT, "filterName": FILTER, "filterEnabled": False})
    disabled, ms = await wait_change(obs, coarse)
    disabled.save(f"{out}/mac-05-disabled.png")
    res["d_disabled"] = {"first_change_ms": ms, "diff_vs_before_bbox": diffbox(disabled, before, thresh=2)}

    await obs.req("SetSourceFilterEnabled", {"sourceName": INPUT, "filterName": FILTER, "filterEnabled": True})
    await asyncio.sleep(0.5)
    await obs.req("RemoveSourceFilter", {"sourceName": INPUT, "filterName": FILTER})
    await asyncio.sleep(0.5)
    removed = await obs.shot()
    removed.save(f"{out}/mac-06-removed.png")
    await obs.winshot(f"{out}/mac-06w-removed-window.png")
    res["d_removed"] = {"diff_vs_before_bbox": diffbox(removed, before, thresh=2)}

    await obs.req("SetStudioModeEnabled", {"studioModeEnabled": False})
    # leave OBS on the original collection; the test collection is removed with the config restore
    await obs.req("SetCurrentSceneCollection", {"sceneCollectionName": res["original_collection"]})
    await asyncio.sleep(2)
    await obs.ws.close()
    print(json.dumps(res, ensure_ascii=False, indent=1))


asyncio.run(main())
