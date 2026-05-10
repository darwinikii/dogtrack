import 'dart:async';
import 'dart:js_interop';
import 'dart:typed_data';
import 'package:web/web.dart' as web;

class WebTileDbService {
  static const String _dbName = 'MapTileCache';
  static const String _storeName = 'tiles';
  static const int _dbVersion = 1;

  static Future<web.IDBDatabase> _openDb() async {
    final completer = Completer<web.IDBDatabase>();
    final request = web.window.indexedDB.open(_dbName, _dbVersion);

    request.onupgradeneeded = (web.IDBVersionChangeEvent e) {
      final db = request.result as web.IDBDatabase;
      if (!db.objectStoreNames.contains(_storeName)) {
        db.createObjectStore(_storeName);
      }
    }.toJS;

    request.onsuccess = (web.Event e) {
      completer.complete(request.result as web.IDBDatabase);
    }.toJS;

    request.onerror = (web.Event e) {
      completer.completeError('IndexedDB açılamadı');
    }.toJS;

    return completer.future;
  }

  static Future<void> saveTile(String url, Uint8List bytes) async {
    final db = await _openDb();
    final transaction = db.transaction(_storeName.toJS, 'readwrite');
    final store = transaction.objectStore(_storeName);
    store.put(bytes.toJS, url.toJS);
  }

  static Future<void> deleteTile(String url) async {
    final db = await _openDb();
    final transaction = db.transaction(_storeName.toJS, 'readwrite');
    final store = transaction.objectStore(_storeName);
    store.delete(url.toJS);
  }

  static Future<Uint8List?> getTile(String url) async {
    final db = await _openDb();
    final transaction = db.transaction(_storeName.toJS, 'readonly');
    final store = transaction.objectStore(_storeName);
    
    final completer = Completer<Uint8List?>();
    final request = store.get(url.toJS);

    request.onsuccess = (web.Event e) {
      final result = request.result;
      if (result != null) {
        final uint8Array = result as JSUint8Array;
        completer.complete(uint8Array.toDart);
      } else {
        completer.complete(null);
      }
    }.toJS;

    request.onerror = (web.Event e) {
      completer.complete(null);
    }.toJS;

    return completer.future;
  }
}
