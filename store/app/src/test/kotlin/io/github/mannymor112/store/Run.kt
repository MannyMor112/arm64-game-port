package io.github.mannymor112.store

import org.junit.internal.TextListener
import org.junit.runner.Description
import org.junit.runner.JUnitCore
import org.junit.runner.Request
import org.junit.runner.manipulation.Filter
import kotlin.system.exitProcess

/** Runs some methods of one test class, for tools/run_tests.sh: CLASS METHOD... */
fun main(args: Array<String>) {
    val wanted = args.drop(1).toSet()
    val filter = object : Filter() {
        override fun shouldRun(d: Description) = !d.isTest || d.methodName.substringBefore('[') in wanted
        override fun describe() = "$wanted"
    }
    val result = JUnitCore().apply { addListener(TextListener(System.out)) }.run(Request.aClass(Class.forName(args[0])).filterWith(filter))
    exitProcess(if (result.wasSuccessful() && result.runCount == wanted.size) 0 else 1)
}
