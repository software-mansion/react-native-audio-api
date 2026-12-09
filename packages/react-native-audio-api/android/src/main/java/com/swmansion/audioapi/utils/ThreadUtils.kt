package com.swmansion.audioapi.utils

import java.util.concurrent.CompletableFuture
import java.util.concurrent.ExecutionException
import java.util.concurrent.TimeUnit
import java.util.concurrent.TimeoutException

/**
 * Blocks the calling thread until the callback [start] hands its [CompletableFuture] to completes
 * it, on whichever thread it runs. A failure is rethrown as is, so its message is what JS sees.
 */
internal fun <T> awaitAnswer(
  timeoutMs: Long = Long.MAX_VALUE,
  start: (CompletableFuture<T>) -> Unit,
): T {
  val answer = CompletableFuture<T>().also(start)
  try {
    return answer.get(timeoutMs, TimeUnit.MILLISECONDS)
  } catch (exception: ExecutionException) {
    throw exception.cause ?: exception
  } catch (exception: TimeoutException) {
    throw IllegalStateException("No answer within $timeoutMs ms; React Native may be shutting down", exception)
  }
}

/** Completes with [error] as an [IllegalStateException], or with success when it is null. */
internal fun CompletableFuture<Unit>.completeWithError(error: String?) =
  if (error == null) complete(Unit) else completeExceptionally(IllegalStateException(error))
