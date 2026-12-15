# Inotia 3 JNI Contract (`libgame.so` <-> Java Wrapper)

## 1. Java -> C Native Exports in `libgame.so` (40 functions)

| Exported Symbol | Address | Size | Notes / RG DS Plus + BananaOS Role |
|---|---:|---:|---|
| `Java_com_com2us_wrapper_WrapperUserDefined_ADStop` | `0x59c41` | 2 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_wrapper_WrapperUserDefined_MarketSelectCallback` | `0x5a085` | 18 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_peppermint_HubBridge_callCSHubInitialize` | `0xcf305` | 56 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_peppermint_HubBridge_hubCallbackWithJSON` | `0xcf33d` | 46 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_inapp_InApp_jniInAppInitialize` | `0xd5160` | 184 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_inapp_InApp_jniInAppUninitialize` | `0xd5218` | 108 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_inapp_InApp_resultPostInApp` | `0xd64b8` | 3616 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_inapp_InApp_resultPostLicense` | `0xd72d8` | 180 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_inapp_InApp_resultPostTarget` | `0xd738c` | 124 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_activeuser_ActiveUser_jniInitialize` | `0xd7409` | 96 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_activeuser_ActiveUser_jniUninitialize` | `0xd7469` | 52 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_activeuser_ActiveUser_jniUserAgreeNotifier` | `0xd78a5` | 8 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_activeuser_ActiveUser_jniActiveUserNotifier` | `0xd78fd` | 8 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_activeuser_ActiveUser_jniNoticeShowPopupNotifier` | `0xd7d39` | 12 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_activeuser_ActiveUser_jniNoticePopupNotifier` | `0xd7d45` | 48 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_mercury_Mercury_nativeMercuryInitialize` | `0xd7d75` | 60 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_mercury_Mercury_nativeMercuryCallBack` | `0xd7db1` | 24 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_mercury_Mercury_nativeMercuryCallBackWithData` | `0xd7ddd` | 60 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_offerwall_Offerwall_nativeOfferwallInitialize` | `0xd846d` | 60 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_offerwall_Offerwall_nativeOfferwallCallBack` | `0xd84a9` | 12 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_module_offerwall_Offerwall_nativeOfferwallRewardCallBack` | `0xd84b5` | 60 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_wrapper_WrapperJinterface_nativeForceStopDownload` | `0xd9c85` | 16 | Input/Text/Notice callbacks |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeCheckQueueEvent` | `0xd9c95` | 64 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperJinterface_nativeUserInput` | `0xd9cd5` | 28 | Input/Text/Notice callbacks |
| `Java_com_com2us_wrapper_WrapperJinterface_nativeWebviewCB` | `0xd9ded` | 24 | Input/Text/Notice callbacks |
| `Java_com_com2us_wrapper_WrapperJinterface_resultPostNotice` | `0xda3cd` | 100 | Input/Text/Notice callbacks |
| `Java_com_com2us_wrapper_WrapperHttp_nativeConnectCB` | `0xdaec9` | 40 | Keep/Stub |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeReDraw` | `0xdafd5` | 16 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeRender` | `0xdafe5` | 14 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeEvent` | `0xdb4e5` | 68 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeResumeClet` | `0xdb529` | 52 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeResume` | `0xdb55d` | 164 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativePause` | `0xdb601` | 32 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativePreInit` | `0xdb621` | 106 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeDone` | `0xdc081` | 352 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperRenderer_nativeInit` | `0xdc411` | 1292 | Core lifecycle/frame loop (Required) |
| `Java_com_com2us_wrapper_WrapperJinterface_nativeDownloadProcess` | `0xdc921` | 516 | Input/Text/Notice callbacks |
| `Java_com_com2us_wrapper_WrapperJinterface_nativeDefaultUserInput` | `0xdd729` | 32 | Input/Text/Notice callbacks |
| `Java_com_com2us_wrapper_WrapperProtection_nativeSetHackAppData` | `0xdf209` | 32 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |
| `Java_com_com2us_wrapper_WrapperProtection_nativeHackAppDataInitialize` | `0xdf539` | 68 | Ads / IAP / DRM / Hive (Bypass/Stub offline) |

## 2. Java `native` Declarations Scanned from `sources/`

- `sources/com/com2us/wrapper/WrapperJinterface.java:108` — `public static native void clickAdWidget(int i);`
- `sources/com/com2us/wrapper/WrapperJinterface.java:110` — `private static native void nativeBillCB(int i, int i2);`
- `sources/com/com2us/wrapper/WrapperJinterface.java:113` — `public static native void nativeDefaultUserInput(int i, byte[] bArr, int i2);`
- `sources/com/com2us/wrapper/WrapperJinterface.java:116` — `public static native void nativeDownloadProcess();`
- `sources/com/com2us/wrapper/WrapperJinterface.java:118` — `private static native void nativeForceStopDownload();`
- `sources/com/com2us/wrapper/WrapperJinterface.java:121` — `public static native void nativeUserInput(int i, int i2, int i3);`
- `sources/com/com2us/wrapper/WrapperJinterface.java:123` — `public static native void nativeWebviewCB(int i);`
- `sources/com/com2us/wrapper/WrapperJinterface.java:125` — `public static native void resultPostNotice(int i);`
- `sources/com/com2us/wrapper/WrapperRenderer.java:52` — `private static native void nativeCheckQueueEvent();`
- `sources/com/com2us/wrapper/WrapperRenderer.java:55` — `public static native void nativeDone();`
- `sources/com/com2us/wrapper/WrapperRenderer.java:57` — `private static native void nativeEvent(int i, int i2, int i3, int i4);`
- `sources/com/com2us/wrapper/WrapperRenderer.java:59` — `private static native void nativeInit(long[] jArr, int[] iArr, int[] iArr2, float[] fArr, Object obj);`
- `sources/com/com2us/wrapper/WrapperRenderer.java:61` — `private static native void nativePause();`
- `sources/com/com2us/wrapper/WrapperRenderer.java:63` — `private static native void nativePreInit(int[] iArr, int i, int i2);`
- `sources/com/com2us/wrapper/WrapperRenderer.java:65` — `private static native void nativeReDraw();`
- `sources/com/com2us/wrapper/WrapperRenderer.java:67` — `private static native void nativeRender(int i);`
- `sources/com/com2us/wrapper/WrapperRenderer.java:69` — `private static native void nativeResume();`
- `sources/com/com2us/wrapper/WrapperRenderer.java:71` — `private static native void nativeResumeClet();`
- `sources/com/com2us/wrapper/WrapperProtection.java:28` — `private native Object[] nativeHackAppDataInitialize(long j, int[] iArr);`
- `sources/com/com2us/wrapper/WrapperProtection.java:31` — `public native void nativeSetHackAppData(String[] strArr, long j);`

## 3. C -> Java JNI Class / String Lookups in `.rodata`

### Class & Package References
- `(Ljava/lang/String;)V`
- `()Ljava/lang/Object;`
- `(Ljava/lang/String;)Ljava/lang/Object;`
- `(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/Object;`
- `(Ljava/lang/String;Ljava/lang/String;I)Ljava/lang/Object;`
- `(Ljava/lang/String;Ljava/lang/String;I)V`
- `(Ljava/lang/String;)I`
- `com/com2us/inotia3/normal/freefull/google/global/android/common/MainActivity`
- `()Ljava/lang/String;`
- `(Lcom/com2us/module/manager/ModuleManager$SERVER_STATE;)V`
- `com/com2us/module/manager/ModuleManager$SERVER_STATE`
- `Lcom/com2us/module/manager/ModuleManager$SERVER_STATE;`
- `(Lcom/com2us/module/manager/ModuleManager$SERVER_STATE;Z)V`
- `(Ljava/lang/String;I)V`
- `(Ljava/lang/String;ILjava/lang/String;)V`
- `(Ljava/lang/String;II)I`
- `(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I`
- `(Ljava/lang/String;II)V`
- `(Ljava/lang/String;III)V`
- `(Ljava/lang/String;Ljava/lang/String)I`
- `(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;II)I`
- `(Ljava/lang/String;Ljava/lang/String;II)I`
- `(Ljava/lang/String;II)I`
- `(Ljava/lang/String;I)I`
- `(Ljava/lang/String;Ljava/lang/String;Z)I`
- `com/com2us/peppermint/HubBridge`
- `(Ljava/lang/String;Z)V`
- `(Ljava/lang/String;Z)I`
- `(Ljava/lang/String;IIII[I)I`
- `com/com2us/wrapper/WrapperJinterface`
- `com/com2us/wrapper/WrapperUserDefined`
- `com/com2us/wrapper/WrapperStatistics`
- `java/lang/String`
- `([B)Ljava/lang/Object;`
- `(Ljava/lang/String;)V`
- `com/com2us/wrapper/HttpManager`
- `(Ljava/lang/String;)I`
- `(ILjava/lang/String;Ljava/lang/String;)I`
- `(ILjava/lang/String;[BI)I`
- `()Ljava/lang/String;`
- `()Ljava/lang/Object;`
- `()Ljava/lang/object;`
- `(Ljava/lang/String;[IZ)Ljava/lang/Object;`
- `(Ljava/lang/String;I[Ljava/lang/String;)V`
- `(I)Ljava/lang/Object;`
- `(Ljava/lang/Object;)Z`
- `Landroid/content/ComponentName;`
- `Ljava/lang/String;`
- `(Lorg/apache/http/HttpEntity;)Ljava/lang/String;`
- `(Ljava/lang/String;)Lorg/json/JSONArray;`
- `(I)Ljava/lang/String;`
- `([Ljava/lang/String;Ljava/lang/String;ZI)I`
- `java/lang/String`
- `(I[Ljava/lang/String;Ljava/lang/String;ZI)I`
- `(Ljava/lang/String;)V`
- `(Ljava/lang/String;ILjava/lang/String;Ljava/lang/String;)V`
- `(Ljava/lang/String;)I`
- `Ljava/lang/String;`

### JNI Method Signatures Referenced
- `([B[B)V`
- `(Ljava/lang/String;)V`
- `()Ljava/lang/Object;`
- `(Ljava/lang/String;)Ljava/lang/Object;`
- `(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/Object;`
- `(Ljava/lang/String;Ljava/lang/String;I)Ljava/lang/Object;`
- `(Ljava/lang/String;Ljava/lang/String;I)V`
- `(Z)V`
- `(Ljava/lang/String;)I`
- `(I)I`
- `()Ljava/lang/String;`
- `(I)V`
- `(Ljava/lang/String;I)V`
- `(Ljava/lang/String;ILjava/lang/String;)V`
- `(Ljava/lang/String;II)I`
- `(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I`
- `(Ljava/lang/String;II)V`
- `(Ljava/lang/String;III)V`
- `(II)I`
- `(Ljava/lang/String;Ljava/lang/String)I`
- `(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;II)I`
- `(Ljava/lang/String;Ljava/lang/String;II)I`
- `(Ljava/lang/String;I)I`
- `(Ljava/lang/String;Ljava/lang/String;Z)I`
- `(II)V`
- `(Ljava/lang/String;Z)V`
- `(B)V`
- `(J)V`
- `(IJJ)V`
- `(Ljava/lang/String;Z)I`
- `(IZ)I`
- `(Z)I`
- `(IIZ)V`
- `([BII)I`
- `(Ljava/lang/String;IIII[I)I`
- `([BIIIII)I`
- `()[F`
- `([B)Ljava/lang/Object;`
- `(III)V`
- `(IIIIII)V`
- `(ILjava/lang/String;Ljava/lang/String;)I`
- `(I[BI)I`
- `(ILjava/lang/String;[BI)I`
- `(II[B)V`
- `()Ljava/lang/object;`
- `([B)V`
- `([B)Z`
- `([B[B)Z`
- `([B)[B`
- `(Ljava/lang/String;[IZ)Ljava/lang/Object;`
- `(Ljava/lang/String;I[Ljava/lang/String;)V`
- `(I[B)I`
- `(I[I)I`
- `(IIIIII)I`
- `(I)Ljava/lang/Object;`
- `(I)Ljava/util/List;`
- `(Ljava/lang/Object;)Z`
- `()Ljava/util/List;`
- `(Lorg/apache/http/client/methods/HttpUriRequest;)Lorg/apache/http/HttpResponse;`
- `()Lorg/apache/http/HttpEntity;`
- `(Lorg/apache/http/HttpEntity;)Ljava/lang/String;`
- `(Ljava/lang/String;)Lorg/json/JSONArray;`
- `(I)Ljava/lang/String;`
- `([Ljava/lang/String;Ljava/lang/String;ZI)I`
- `(I[Ljava/lang/String;Ljava/lang/String;ZI)I`
- `(Ljava/lang/String;ILjava/lang/String;Ljava/lang/String;)V`
