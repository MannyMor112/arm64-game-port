# Keep readable stack traces in bug reports.
-keepattributes SourceFile,LineNumberTable
-renamesourcefileattribute SourceFile
# okhttp 4 refers to optional TLS providers that Android does not have.
-dontwarn org.conscrypt.**
-dontwarn org.bouncycastle.**
-dontwarn org.openjsse.**
