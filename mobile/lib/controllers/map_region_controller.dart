import 'dart:async';
import 'package:flutter/material.dart';
import 'package:flutter_map/flutter_map.dart';
import '../models/offline_region.dart';
import '../models/map_provider.dart';
import '../services/offline_map_service.dart';

class MapRegionController extends ChangeNotifier {
  List<OfflineRegion> _regions = [];
  List<OfflineRegion> get regions => _regions;

  MapProvider _selectedProvider = MapProvider.osm;
  MapProvider get selectedProvider => _selectedProvider;

  LatLngBounds? _selectedRegionBounds;
  LatLngBounds? get selectedRegionBounds => _selectedRegionBounds;

  bool _isLoading = false;
  bool get isLoading => _isLoading;

  final Map<String, double> _activeDownloadsProgress = {};
  Map<String, double> get activeDownloads => _activeDownloadsProgress;

  final OfflineMapService _mapService = OfflineMapService.instance;

  MapRegionController() {
    _loadSavedRegions();
  }

  void setProvider(MapProvider provider) {
    _selectedProvider = provider;
    notifyListeners();
  }

  void startDownload(String name) {
    _activeDownloadsProgress[name] = 0.0;
    notifyListeners();
  }

  void updateDownloadProgress(String name, double progress) {
    _activeDownloadsProgress[name] = progress;
    notifyListeners();
  }

  void completeDownload(String name) {
    _activeDownloadsProgress.remove(name);
    notifyListeners();
  }

  Future<void> cancelDownload(String name) async {
    if (_activeDownloadsProgress.containsKey(name)) {
      await _mapService.cancelDownload(name);
      _activeDownloadsProgress.remove(name);
      notifyListeners();
    }
  }

  void selectRegion(LatLngBounds? bounds) {
    _selectedRegionBounds = bounds;
    notifyListeners();
  }

  Future<void> refreshRegions() async {
    await _loadSavedRegions();
  }

  Future<void> _loadSavedRegions() async {
    _isLoading = true;
    notifyListeners();

    try {
      _regions = await _mapService.getSavedRegions();
    } catch (e) {
      debugPrint("Load saved regions error: $e");
    }

    _isLoading = false;
    notifyListeners();
  }

  Future<void> registerRegion(String storeName) async {
    await refreshRegions();
  }

  Future<void> deleteRegion(OfflineRegion region) async {
    await _mapService.deleteRegion(region.name);

    if (_selectedRegionBounds == region.bounds) {
      _selectedRegionBounds = null;
    }

    _regions.removeWhere((r) => r.name == region.name);
    notifyListeners();
  }

  Future<void> addRegion(OfflineRegion region) async {
    _regions.add(region);
    notifyListeners();
  }
}
