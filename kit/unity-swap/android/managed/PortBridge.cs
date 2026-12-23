using System;
using UnityEngine;
using UnityEngine.SceneManagement;

namespace DigimonPort
{
    /// Tells the Android overlay whether a fight is being played (stick) or a menu is open (arrows).
    /// Loaded through ScriptingAssemblies.json / RuntimeInitializeOnLoads.json; the game's own code is untouched.
    public static class PortBridge
    {
        static Gameplay gameplay;
        static AndroidJavaClass activity;
        static int last = -1;

        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.AfterSceneLoad)]
        static void Init()
        {
            try
            {
                activity = new AndroidJavaClass("com.draco74.projectdigimon.DigimonActivity");
                SceneManager.sceneLoaded += OnScene;
                Application.onBeforeRender += Tick;
                Camera.onPreCull += c => Tick(); // every rendered frame, paused or not
                Find();
                Tick();
            }
            catch (Exception e) { Debug.LogWarning("PortBridge: " + e); }
        }

        static void OnScene(Scene s, LoadSceneMode m)
        {
            Debug.Log("PortBridge scene: " + s.name);
            Find();
        }

        static void Find() { gameplay = UnityEngine.Object.FindObjectOfType<Gameplay>(); }

        static void Tick()
        {
            int now = gameplay != null && !Gameplay.isPaused ? 1 : 0;
            if (now == last) return;
            last = now;
            try { activity.CallStatic("setFightMode", now == 1); }
            catch (Exception e) { Debug.LogWarning("PortBridge: " + e); }
        }
    }
}
