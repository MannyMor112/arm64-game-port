#!/usr/bin/env bash
# Compile android/managed/PortBridge.cs and register it with the player. usage: build_port_bridge.sh DOTNET_DIR
set -euo pipefail
cd "$(dirname "$0")/.."
M=build/android_data/Managed
export DOTNET_ROOT="$1" DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
"$1/dotnet" "$1"/sdk/*/Roslyn/bincore/csc.dll -nologo -noconfig -nostdlib -target:library -optimize+ -out:$M/PortBridge.dll \
  -r:$M/mscorlib.dll -r:$M/netstandard.dll -r:$M/UnityEngine.CoreModule.dll -r:$M/UnityEngine.AndroidJNIModule.dll -r:$M/Assembly-CSharp.dll \
  android/managed/PortBridge.cs
python3 - <<'P'
import json
p='build/android_data/ScriptingAssemblies.json'; s=json.load(open(p))
if 'PortBridge.dll' not in s['names']: s['names'].append('PortBridge.dll'); s['types'].append(16)
json.dump(s,open(p,'w'),separators=(',',':'))
p='build/android_data/RuntimeInitializeOnLoads.json'; r=json.load(open(p))
r['root']=[x for x in r['root'] if x['assemblyName']!='PortBridge']+[dict(assemblyName='PortBridge',nameSpace='DigimonPort',className='PortBridge',methodName='Init',loadTypes=0,isUnityClass=False)]
json.dump(r,open(p,'w'),separators=(',',':'))
P
ls -l $M/PortBridge.dll
