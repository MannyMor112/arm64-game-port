package io.github.mannymor112.store.core

/** Everything that ties this app to one particular store. */
object Config {
    /** Tried in order. The second one serves the same file when GitHub Pages is down. */
    val CATALOG_URLS = listOf(
        "https://mannymor112.github.io/recomp-games/store/v1/catalog.json",
        "https://raw.githubusercontent.com/MannyMor112/recomp-games/main/docs/store/v1/catalog.json",
    )
    const val WEBSITE = "https://mannymor112.github.io/recomp-games/"
    const val ISSUES = "https://github.com/MannyMor112/recomp-games/issues"

    /** Public halves of the catalog keys. The backup key takes over if the primary one is lost. */
    val CATALOG_KEYS = mapOf(
        "primary" to "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE+N5wYBeHnyh+4YT5Z3OO5NV4w4H/bmzmPz0hlAEBckp4nC7q8DmRd4qVmDjo7FF15oBo9k3geJ4kkMDYJJTWKg==",
        "backup" to "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEjcf1hqAmvrYqif641K7udqvfgmQN9gmsnsj09M1+YyvVLWtk7OoZ4mfjYVNgtXrcve6SPX28caTxJNcTaCPdMg==",
    )
}
