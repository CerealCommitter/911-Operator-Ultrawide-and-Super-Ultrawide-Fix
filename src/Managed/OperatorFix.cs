// 911 Operator - Ultrawide & Super-Ultrawide Fix: managed helper.
//
// Loaded into the game by version.dll (see Mono.cpp) and compiled against the game's own
// mscorlib / UnityEngine assemblies (Unity 5.4, .NET 2.0 profile).
//
// What it does on screens wider than 16:9:
//   * UI: many of the game's canvases are set to grow with the screen WIDTH (built for 1920x1080),
//     so at 32:9 they are drawn ~2.7x too big and cut off at the top and bottom. Each canvas is
//     given the scale it would have on a 16:9 screen of the same height.
//   (more below as they are added)
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using UnityEngine;
using UnityEngine.SceneManagement;
using UnityEngine.UI;

namespace OperatorFix
{
    internal static class Native
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string s);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Setting(string name);
    }

    public static class Loader
    {
        public static void Init()
        {
            var go = new GameObject("OperatorFix");
            UnityEngine.Object.DontDestroyOnLoad(go);
            go.hideFlags = HideFlags.HideAndDontSave;
            go.AddComponent<Fixer>();
        }
    }

    public class Fixer : MonoBehaviour
    {
        const float kRefAspect = 16f / 9f;

        struct ScalerOrig { public CanvasScaler.ScaleMode mode; public float match; public float scale; }
        readonly Dictionary<int, ScalerOrig> scalerOrig = new Dictionary<int, ScalerOrig>();

        bool debug;
        float nextScan;
        int lastW, lastH;

        void Awake()
        {
            debug = Native.Setting("Debug") != 0;
            Native.Log("helper running; screen " + Screen.width + "x" + Screen.height);
            SceneManager.sceneLoaded += OnSceneLoaded;
        }

        void OnSceneLoaded(Scene s, LoadSceneMode m)
        {
            Native.Log("scene loaded: " + s.name + " (index " + s.buildIndex + ", " + m + ")");
            nextScan = 0;
            if (debug) Dump();
        }

        static bool Wide { get { return Screen.height > 0 && (float)Screen.width / Screen.height > kRefAspect + 0.01f; } }

        void Update()
        {
            if (Screen.width != lastW || Screen.height != lastH) {
                lastW = Screen.width; lastH = Screen.height;
                Native.Log("screen size " + lastW + "x" + lastH);
                nextScan = 0;
            }
            if (Time.unscaledTime >= nextScan) {
                nextScan = Time.unscaledTime + 0.25f;
                FixScalers();
            }
            if (debug && Input.GetKeyDown(KeyCode.F10) && (Input.GetKey(KeyCode.LeftControl) || Input.GetKey(KeyCode.RightControl)))
                Dump();
        }

        // ------------------------------------------------------------ UI scale
        void FixScalers()
        {
            bool wide = Wide;
            float W = Screen.width, H = Screen.height;
            foreach (CanvasScaler s in Resources.FindObjectsOfTypeAll(typeof(CanvasScaler))) {
                if (s == null || !s.gameObject.scene.IsValid()) continue;  // skip prefab assets
                var canvas = s.GetComponent<Canvas>();
                if (canvas == null || canvas.renderMode == RenderMode.WorldSpace) continue;  // world-space: match unused
                int id = s.GetInstanceID();
                ScalerOrig o;
                if (!scalerOrig.TryGetValue(id, out o)) {
                    if (s.uiScaleMode != CanvasScaler.ScaleMode.ScaleWithScreenSize) continue;
                    o.mode = s.uiScaleMode; o.match = s.matchWidthOrHeight; o.scale = s.scaleFactor;
                    scalerOrig[id] = o;
                    if (s.screenMatchMode != CanvasScaler.ScreenMatchMode.MatchWidthOrHeight)
                        Native.Log("canvas '" + s.name + "' uses match mode " + s.screenMatchMode + " (left alone)");
                }
                if (s.screenMatchMode != CanvasScaler.ScreenMatchMode.MatchWidthOrHeight) continue;

                if (!wide) {
                    if (s.uiScaleMode != o.mode) s.uiScaleMode = o.mode;
                    if (s.matchWidthOrHeight != o.match) s.matchWidthOrHeight = o.match;
                    continue;
                }
                // Scale this canvas would get on a 16:9 screen of the same height
                // (CanvasScaler blends the width and height ratios in log space).
                Vector2 r = s.referenceResolution;
                float lw16 = Mathf.Log(H * kRefAspect / r.x), lh = Mathf.Log(H / r.y), lw = Mathf.Log(W / r.x);
                float target = Mathf.Lerp(lw16, lh, o.match);  // log of wanted scale
                // Same scale on this screen: solve lerp(lw, lh, m) = target for m.
                float m = Mathf.Abs(lh - lw) < 1e-5f ? o.match : (target - lw) / (lh - lw);
                if (m >= 0f && m <= 1f) {
                    if (s.uiScaleMode != CanvasScaler.ScaleMode.ScaleWithScreenSize) s.uiScaleMode = CanvasScaler.ScaleMode.ScaleWithScreenSize;
                    if (Mathf.Abs(s.matchWidthOrHeight - m) > 1e-4f) {
                        s.matchWidthOrHeight = m;
                        if (debug) Native.Log("canvas '" + Path(s.transform) + "' match " + o.match + " -> " + m);
                    }
                } else {
                    float f = Mathf.Exp(target);
                    if (s.uiScaleMode != CanvasScaler.ScaleMode.ConstantPixelSize) s.uiScaleMode = CanvasScaler.ScaleMode.ConstantPixelSize;
                    if (Mathf.Abs(s.scaleFactor - f) > 1e-4f) s.scaleFactor = f;
                }
            }
        }

        // ------------------------------------------------------------ menu backdrop
        // The main menu (scene "Menu") is a 3D room seen through a perspective camera. The
        // painted backdrop ("BackgroundSprites/Background") only covers about 2.16:1, so on wider
        // screens the camera sees past it (empty Unity sky, stray truss). The camera's viewport is
        // narrowed to what the backdrop covers, centred, with black at the sides.
        Camera menuCam;
        Rect menuCamRect;
        SpriteRenderer menuBackdrop;
        Camera blackCam;
        string menuScene;

        void LateUpdate()
        {
            FixMenuCamera();
            ClampMapCamera(null);
        }

        // ------------------------------------------------------------ duty map
        // The duty map is drawn by an orthographic camera under "CameraCtrl" (game script
        // CameraWork). Its sideways limits are fixed numbers that keep a 16:9 view on the city
        // image; a 32:9 view is twice as wide and runs off the image into black. The camera is
        // kept so its view stays on the city image ("City" / "CityBig" sprites); if the view is
        // wider than the image (zoomed far out) the image is centred.
        MonoBehaviour cameraWork;
        Camera mapCam;
        SpriteRenderer mapCity, mapCityBig;
        System.Reflection.FieldInfo fIgnoreLimits;
        string mapScene;
        bool mapHooked;

        void FindMap()
        {
            string scene = SceneManager.GetActiveScene().name;
            if (scene == mapScene && (cameraWork != null || Time.frameCount % 30 != 0)) return;
            mapScene = scene;
            cameraWork = null; mapCam = null; mapCity = null; mapCityBig = null;
            foreach (MonoBehaviour b in FindObjectsOfType<MonoBehaviour>()) {
                if (b != null && b.GetType().Name == "CameraWork") { cameraWork = b; break; }
            }
            if (cameraWork == null) return;
            mapCam = cameraWork.GetComponentInChildren<Camera>();
            fIgnoreLimits = cameraWork.GetType().GetField("ignoreLimits", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic);
            Transform map = cameraWork.transform.parent != null ? cameraWork.transform.parent.Find("Map") : null;
            if (map != null) {
                Transform t = map.Find("City"); if (t != null) mapCity = t.GetComponent<SpriteRenderer>();
                t = map.Find("CityBig"); if (t != null) mapCityBig = t.GetComponent<SpriteRenderer>();
            }
            Native.Log("map: camera " + (mapCam != null ? mapCam.name : "none") + ", City " + (mapCity != null) + ", CityBig " + (mapCityBig != null));
            if (!mapHooked) { Camera.onPreCull += ClampMapCamera; mapHooked = true; }
        }

        void ClampMapCamera(Camera rendering)
        {
            if (rendering == null) FindMap();
            if (cameraWork == null || mapCam == null || !mapCam.orthographic) return;
            if (rendering != null && rendering != mapCam) return;
            if (!Wide || !cameraWork.isActiveAndEnabled) return;
            if (fIgnoreLimits != null && (bool)fIgnoreLimits.GetValue(cameraWork)) return;

            bool any = false;
            float min = 0, max = 0;
            foreach (SpriteRenderer r in new[] { mapCity, mapCityBig }) {
                if (r == null || !r.enabled || !r.gameObject.activeInHierarchy || r.sprite == null) continue;
                Bounds b = r.bounds;
                if (!any) { min = b.min.x; max = b.max.x; any = true; }
                else { min = Mathf.Min(min, b.min.x); max = Mathf.Max(max, b.max.x); }
            }
            if (!any) return;

            float half = mapCam.orthographicSize * mapCam.aspect;
            float cx = mapCam.transform.position.x;
            float x = max - min <= 2f * half ? (min + max) * 0.5f : Mathf.Clamp(cx, min + half, max - half);
            if (Mathf.Abs(x - cx) > 1e-3f) {
                Transform t = cameraWork.transform;  // move the rig the game moves, so it stays in step
                Vector3 p = t.position;
                p.x += x - cx;
                t.position = p;
            }
        }

        void FixMenuCamera()
        {
            string scene = SceneManager.GetActiveScene().name;
            if (scene != menuScene) {
                menuScene = scene;
                menuCam = null; menuBackdrop = null;
                if (scene == "Menu") {
                    foreach (SpriteRenderer r in FindObjectsOfType<SpriteRenderer>())
                        if (r.name == "Background" && r.transform.parent != null && r.transform.parent.name == "BackgroundSprites") { menuBackdrop = r; break; }
                    menuCam = Camera.main;
                    if (menuCam != null) menuCamRect = menuCam.rect;
                    Native.Log("menu: camera " + (menuCam != null ? menuCam.name : "none") + ", backdrop " + (menuBackdrop != null ? "found" : "not found"));
                }
            }
            bool boxed = false;
            if (menuCam != null && menuBackdrop != null && !menuCam.orthographic && menuCam.isActiveAndEnabled && Wide) {
                Bounds b = menuBackdrop.bounds;
                Vector3 cp = menuCam.transform.position;
                float dist = b.center.z - cp.z;
                if (dist > 0.01f) {
                    float halfH = dist * Mathf.Tan(menuCam.fieldOfView * 0.5f * Mathf.Deg2Rad);
                    float halfW = Mathf.Min(b.max.x - cp.x, cp.x - b.min.x);
                    float maxAspect = Mathf.Max(kRefAspect, halfW / halfH);
                    float screenAspect = (float)Screen.width / Screen.height;
                    if (screenAspect > maxAspect + 0.01f) {
                        float w = maxAspect / screenAspect;
                        Rect want = new Rect((1f - w) * 0.5f, menuCamRect.y, w, menuCamRect.height);
                        if (menuCam.rect != want) menuCam.rect = want;
                        boxed = true;
                    }
                }
            }
            if (!boxed && menuCam != null && menuCam.rect != menuCamRect) menuCam.rect = menuCamRect;
            SetBlackBackground(boxed);
        }

        // A camera that draws nothing but clears the whole screen to black, behind everything,
        // so the area outside a narrowed viewport is black instead of left-over pixels.
        void SetBlackBackground(bool on)
        {
            if (on && blackCam == null) {
                var go = new GameObject("OperatorFix Black Background");
                go.hideFlags = HideFlags.HideAndDontSave;
                DontDestroyOnLoad(go);
                blackCam = go.AddComponent<Camera>();
                blackCam.clearFlags = CameraClearFlags.SolidColor;
                blackCam.backgroundColor = Color.black;
                blackCam.cullingMask = 0;
                blackCam.depth = -100;
                blackCam.useOcclusionCulling = false;
                blackCam.orthographic = true;
            }
            if (blackCam != null && blackCam.enabled != on) blackCam.enabled = on;
        }

        // ------------------------------------------------------------ diagnostics
        static string Path(Transform t)
        {
            string p = t.name;
            for (t = t.parent; t != null; t = t.parent) p = t.name + "/" + p;
            return p;
        }

        void Dump()
        {
            Native.Log("---- dump: scene " + SceneManager.GetActiveScene().name + ", screen " + Screen.width + "x" + Screen.height);
            foreach (Camera c in Camera.allCameras)
                Native.Log("camera '" + Path(c.transform) + "' depth " + c.depth + (c.orthographic ? " ortho " + c.orthographicSize : " fov " + c.fieldOfView) +
                           " rect " + c.rect + " pos " + c.transform.position + " rot " + c.transform.eulerAngles + " clear " + c.clearFlags +
                           " mask 0x" + c.cullingMask.ToString("X") + " near " + c.nearClipPlane + " far " + c.farClipPlane +
                           (c.targetTexture != null ? " RT " + c.targetTexture.width + "x" + c.targetTexture.height : ""));
            foreach (Canvas cv in Resources.FindObjectsOfTypeAll(typeof(Canvas))) {
                if (cv == null || !cv.gameObject.scene.IsValid() || !cv.isRootCanvas) continue;
                var sc = cv.GetComponent<CanvasScaler>();
                ScalerOrig o;
                string so = sc == null ? "no scaler" : sc.uiScaleMode + " ref " + sc.referenceResolution + " match " + sc.matchWidthOrHeight +
                            (sc != null && scalerOrig.TryGetValue(sc.GetInstanceID(), out o) ? " (orig " + o.match + ")" : "");
                Native.Log("canvas '" + Path(cv.transform) + "' " + (cv.gameObject.activeInHierarchy ? "active" : "inactive") + " " + cv.renderMode +
                           (cv.worldCamera != null ? " cam " + cv.worldCamera.name : "") + " order " + cv.sortingOrder + " scale " + cv.scaleFactor + " " + so);
            }
            foreach (MonoBehaviour b in FindObjectsOfType<MonoBehaviour>()) {
                if (b == null || b.GetType().Name != "CameraWork") continue;
                string f = "";
                foreach (var fi in b.GetType().GetFields(System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic)) {
                    if (fi.FieldType.IsPrimitive) f += " " + fi.Name + "=" + fi.GetValue(b);
                }
                Native.Log("CameraWork on '" + Path(b.transform) + "' pos " + b.transform.position + f);
            }
            foreach (Renderer r in FindObjectsOfType<Renderer>()) {
                Bounds bd = r.bounds;
                if (bd.size.x < 50 && bd.size.y < 50) continue;
                Native.Log("big renderer '" + Path(r.transform) + "' " + r.GetType().Name + " bounds " + bd.center + " size " + bd.size + " layer " + r.gameObject.layer);
            }
            Native.Log("---- end dump");
        }
    }
}
