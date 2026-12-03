package com.swmansion.audioapi.system.notification

/**
 * What a host passes to `showNotification`: JSON-like values (String, Boolean, Double, nested
 * maps). The accessors read like `ReadableMap`'s and throw the same way on a wrong type.
 */
typealias NotificationOptions = Map<String, Any?>

fun NotificationOptions.hasKey(key: String): Boolean = containsKey(key)

fun NotificationOptions.getString(key: String): String? = this[key] as String?

fun NotificationOptions.getBoolean(key: String): Boolean = this[key] as Boolean

fun NotificationOptions.getDouble(key: String): Double = (this[key] as Number).toDouble()

fun NotificationOptions.getInt(key: String): Int = (this[key] as Number).toInt()

@Suppress("UNCHECKED_CAST")
fun NotificationOptions.getMap(key: String): NotificationOptions? = this[key] as NotificationOptions?

fun NotificationOptions.isMap(key: String): Boolean = this[key] is Map<*, *>
