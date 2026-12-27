package io.github.mannymor112.store

import io.github.mannymor112.store.core.*

const val CERT = "aa11aa11aa11aa11aa11aa11aa11aa11aa11aa11aa11aa11aa11aa11aa11aa11"
const val OTHER_CERT = "bb22bb22bb22bb22bb22bb22bb22bb22bb22bb22bb22bb22bb22bb22bb22bb22"

fun game(
    pkg: String = "org.example.game", version: Long = 2, name: String = "Game", signers: List<String> = listOf(CERT),
    sha: String = "0".repeat(64), url: String = "https://example.org/game.apk", size: Long = 1000, minSdk: Int = 29,
) = App(
    id = pkg, packageName = pkg, name = name, signers = signers,
    release = Release(version, "$version.0", minSdk = minSdk, files = listOf(Part(url, size)), sha256 = sha),
)

fun installed(version: Long = 1, signer: String = CERT, byUs: Boolean = true) = Installed(version, "$version.0", setOf(signer), byUs)
