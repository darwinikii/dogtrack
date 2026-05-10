import 'dart:async';
import 'dart:convert';
import 'dart:math';
import 'package:flutter/material.dart';
import 'package:flutter_map/flutter_map.dart';
import 'package:http/http.dart' as http;
import 'package:latlong2/latlong.dart';
import 'package:provider/provider.dart';
import '../controllers/map_region_controller.dart';
import '../services/offline_map_service.dart';
import '../services/map_tile_manager_service.dart';
import '../models/map_provider.dart';

class AreaSelectionScreen extends StatefulWidget {
  const AreaSelectionScreen({super.key});

  @override
  State<AreaSelectionScreen> createState() => _AreaSelectionScreenState();
}

class _AreaSelectionScreenState extends State<AreaSelectionScreen> {
  final MapController _mapController = MapController();
  final ValueNotifier<LatLngBounds?> _currentBoundsNotifier =
      ValueNotifier<LatLngBounds?>(null);
  MapProvider _selectedProvider = MapProvider.osm;
  
  RangeValues _zoomRange = const RangeValues(1, 14);
  int _estimatedTileCount = 0;
  String _estimatedSize = "Hesaplanıyor...";
  Timer? _estimationTimer;
  bool _isFetchingName = false;

  @override
  void initState() {
    super.initState();
    _selectedProvider = context.read<MapRegionController>().selectedProvider;
    WidgetsBinding.instance.addPostFrameCallback((_) {
      _updateEstimation();
    });
  }

  @override
  void dispose() {
    _estimationTimer?.cancel();
    _currentBoundsNotifier.dispose();
    _mapController.dispose();
    super.dispose();
  }

  void _updateEstimation() {
    _estimationTimer?.cancel();
    _estimationTimer = Timer(const Duration(milliseconds: 300), () async {
      final bounds = _mapController.camera.visibleBounds;
      final counts = await OfflineMapService.instance.estimateTileCount(
        bounds: bounds,
        provider: _selectedProvider,
        minZoom: _zoomRange.start.round(),
        maxZoom: _zoomRange.end.round(),
      );
      
      int totalCount = 0;
      double totalSizeInBytes = 0;
      
      counts.forEach((zoom, count) {
        totalCount += count;
        // Weighted size estimation per zoom level
        double avgTileSize;
        if (zoom <= 10) {
          avgTileSize = 10 * 1024; // 10KB
        } else if (zoom <= 14) {
          avgTileSize = 25 * 1024; // 25KB
        } else if (zoom <= 16) {
          avgTileSize = 45 * 1024; // 45KB
        } else {
          avgTileSize = 80 * 1024; // 80KB for high detail/satellite
        }
        
        // Satellite imagery is generally larger
        if (_selectedProvider == MapProvider.googleSatellite) {
          avgTileSize *= 1.5;
        }
        
        totalSizeInBytes += count * avgTileSize;
      });
      
      if (mounted) {
        setState(() {
          _estimatedTileCount = totalCount;
          _estimatedSize = _formatSize(totalSizeInBytes);
        });
      }
    });
  }

  String _formatSize(num bytes) {
    if (bytes <= 0) return "0 B";
    const suffixes = ["B", "KB", "MB", "GB", "TB"];
    var i = (log(bytes) / log(1024)).floor();
    i = i.clamp(0, suffixes.length - 1);
    return "${(bytes / pow(1024, i)).toStringAsFixed(1)} ${suffixes[i]}";
  }

  Future<Map<String, dynamic>?> _fetchAddress(LatLng point, int zoom) async {
    try {
      final url = Uri.parse(
        'https://nominatim.openstreetmap.org/reverse?format=json&lat=${point.latitude}&lon=${point.longitude}&zoom=$zoom&addressdetails=1',
      );
      
      final response = await http.get(url, headers: {
        'User-Agent': MapTileManagerService.userAgent,
        'Accept-Language': 'tr,en',
      });

      if (response.statusCode == 200) {
        final data = jsonDecode(response.body);
        return data['address'] as Map<String, dynamic>?;
      }
    } catch (e) {
      debugPrint("Address fetch error: $e");
    }
    return null;
  }

  String? _getValue(Map<String, dynamic> address, List<String> keys) {
    for (final key in keys) {
      if (address.containsKey(key) && address[key] != null) {
        return address[key].toString();
      }
    }
    return null;
  }

  Future<String?> _suggestRegionName(LatLng center) async {
    // Use the current map zoom level for naming precision
    final zoom = _mapController.camera.zoom.round().clamp(1, 18);
    final address = await _fetchAddress(center, zoom);
    if (address == null) return null;

    final country = address['country']?.toString();
    if (country == null) return null;

    final levels = [
      ['neighbourhood', 'suburb', 'quarter', 'village', 'hamlet'],
      ['town', 'city_district', 'district', 'municipality', 'city', 'county'],
      ['province', 'state'],
    ];

    String? specificName;
    for (final levelKeys in levels) {
      specificName = _getValue(address, levelKeys);
      if (specificName != null) break;
    }
    
    if (specificName == null) {
      return country;
    }
    
    return "$country $specificName";
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: const Text("İndirilecek Alanı Seçin")),
      body: Stack(
        children: [
          FlutterMap(
            mapController: _mapController,
            options: MapOptions(
              initialCenter: const LatLng(39.9334, 32.8597),
              initialZoom: 6,
              onPositionChanged: (position, hasGesture) {
                _currentBoundsNotifier.value =
                    _mapController.camera.visibleBounds;
                _updateEstimation();
              },
            ),
            children: [
              MapTileManagerService.getTileLayer(
                provider: _selectedProvider,
                useCache: false,
              ),
              ValueListenableBuilder<LatLngBounds?>(
                valueListenable: _currentBoundsNotifier,
                builder: (context, bounds, _) {
                  if (bounds == null) return const SizedBox.shrink();
                  return PolygonLayer(
                    polygons: [
                      Polygon(
                        points: [
                          bounds.southWest,
                          LatLng(bounds.north, bounds.west),
                          bounds.northEast,
                          LatLng(bounds.south, bounds.east),
                        ],
                        color: Colors.blue.withValues(alpha: 0.1),
                        borderColor: Colors.blue,
                        borderStrokeWidth: 2,
                      ),
                    ],
                  );
                },
              ),
            ],
          ),
          IgnorePointer(
            child: Center(
              child: Container(
                width: MediaQuery.of(context).size.width * 0.8,
                height: MediaQuery.of(context).size.height * 0.5,
                decoration: BoxDecoration(
                  border: Border.all(color: Colors.blue, width: 2),
                  color: Colors.blue.withValues(alpha: 0.05),
                ),
              ),
            ),
          ),
          Positioned(
            bottom: 24,
            left: 24,
            right: 24,
            child: Card(
              elevation: 8,
              shape: RoundedRectangleBorder(
                borderRadius: BorderRadius.circular(16),
              ),
              child: Padding(
                padding: const EdgeInsets.all(16.0),
                child: Column(
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    Row(
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: [
                        const Text(
                          "Zoom Seviyesi:",
                          style: TextStyle(fontWeight: FontWeight.bold),
                        ),
                        Text(
                          "${_zoomRange.start.round()} - ${_zoomRange.end.round()}",
                          style: const TextStyle(color: Colors.blue, fontWeight: FontWeight.bold),
                        ),
                      ],
                    ),
                    RangeSlider(
                      values: _zoomRange,
                      min: 1,
                      max: 18,
                      divisions: 17,
                      labels: RangeLabels(
                        _zoomRange.start.round().toString(),
                        _zoomRange.end.round().toString(),
                      ),
                      onChanged: (values) {
                        setState(() => _zoomRange = values);
                        _updateEstimation();
                      },
                    ),
                    const Divider(),
                    Row(
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: [
                        const Text("Tahmini Boyut:"),
                        Text(
                          "~$_estimatedSize ($_estimatedTileCount tile)",
                          style: const TextStyle(fontWeight: FontWeight.bold),
                        ),
                      ],
                    ),
                    const SizedBox(height: 16),
                    ElevatedButton.icon(
                      onPressed: _isFetchingName ? null : () => _handleDownloadClick(context),
                      icon: _isFetchingName 
                          ? const SizedBox(width: 20, height: 20, child: CircularProgressIndicator(strokeWidth: 2))
                          : const Icon(Icons.download),
                      label: Text(_isFetchingName ? "Konum Hesaplanıyor..." : "Bu Alanı İndir"),
                      style: ElevatedButton.styleFrom(
                        minimumSize: const Size.fromHeight(50),
                        shape: RoundedRectangleBorder(
                          borderRadius: BorderRadius.circular(12),
                        ),
                      ),
                    ),
                  ],
                ),
              ),
            ),
          ),
        ],
      ),
    );
  }

  Future<void> _handleDownloadClick(BuildContext context) async {
    setState(() => _isFetchingName = true);
    
    final center = _mapController.camera.center;
    final suggestedName = await _suggestRegionName(center);
    
    if (mounted) {
      setState(() => _isFetchingName = false);
      _showNameDialog(context, suggestedName);
    }
  }

  void _showNameDialog(BuildContext context, String? suggestedName) {
    if (!OfflineMapService.instance.isSupported) {
      ScaffoldMessenger.of(context).showSnackBar(
        const SnackBar(content: Text("Bu platformda harita indirme desteklenmiyor.")),
      );
      return;
    }

    final TextEditingController nameController = TextEditingController(text: suggestedName);
    final mapRegionController = context.read<MapRegionController>();

    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text("Bölge Adı"),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              "Kaynak: ${_selectedProvider.displayName}",
              style: const TextStyle(
                fontWeight: FontWeight.bold,
                color: Colors.blue,
              ),
            ),
            Text(
              "Zoom: ${_zoomRange.start.round()} - ${_zoomRange.end.round()}",
              style: const TextStyle(fontSize: 12),
            ),
            const SizedBox(height: 12),
            TextField(
              controller: nameController,
              decoration: const InputDecoration(
                hintText: "Örn: Turkey Ankara",
                border: OutlineInputBorder(),
              ),
              autofocus: true,
            ),
          ],
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text("İptal"),
          ),
          ElevatedButton(
            onPressed: () {
              final name = nameController.text.trim();
              if (name.isNotEmpty) {
                Navigator.pop(context);
                _startDownload(context, mapRegionController, name);
              }
            },
            child: const Text("İndirmeyi Başlat"),
          ),
        ],
      ),
    );
  }

  Future<void> _startDownload(
    BuildContext context,
    MapRegionController controller,
    String name,
  ) async {
    final bounds = _mapController.camera.visibleBounds;
    final provider = _selectedProvider;
    final minZoom = _zoomRange.start.round();
    final maxZoom = _zoomRange.end.round();

    if (!context.mounted) return;
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(content: Text('"$name" bölgesi indirmesi başlatıldı.')),
    );

    controller.startDownload(name);

    await OfflineMapService.instance.downloadRegion(
      name: name,
      bounds: bounds,
      provider: provider,
      minZoom: minZoom,
      maxZoom: maxZoom,
      onProgress: (progress) {
        controller.updateDownloadProgress(name, progress);
      },
      onComplete: () {
        controller.completeDownload(name);
        controller.registerRegion(name);
      },
      onError: (error) {
        controller.completeDownload(name);
        debugPrint("Download error: $error");
      },
    );
  }
}
