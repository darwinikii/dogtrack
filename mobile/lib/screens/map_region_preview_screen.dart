import 'package:flutter/material.dart';
import 'package:flutter_map/flutter_map.dart';
import 'package:latlong2/latlong.dart';
import 'package:provider/provider.dart';
import '../controllers/map_region_controller.dart';
import '../models/offline_region.dart';
import '../services/map_tile_manager_service.dart';

class MapRegionPreviewScreen extends StatefulWidget {
  final OfflineRegion region;

  const MapRegionPreviewScreen({super.key, required this.region});

  @override
  State<MapRegionPreviewScreen> createState() => _MapRegionPreviewScreenState();
}

class _MapRegionPreviewScreenState extends State<MapRegionPreviewScreen> {
  final MapController _mapController = MapController();
  late final List<OfflineRegion> _allRegions;

  @override
  void initState() {
    super.initState();
    _allRegions = context.read<MapRegionController>().regions;
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: Text(widget.region.name)),
      body: Stack(
        children: [
          FlutterMap(
            mapController: _mapController,
            options: MapOptions(
              initialCameraFit: CameraFit.bounds(
                bounds: widget.region.bounds,
                padding: const EdgeInsets.all(50),
              ),
            ),
            children: [
              MapTileManagerService.getTileLayer(
                provider: widget.region.provider,
                additionalStores: [
                  widget.region.name,
                  ..._allRegions.map((r) => r.name),
                ],
              ),
              PolygonLayer(
                polygons: _allRegions.map((r) {
                  final isCurrent = r.name == widget.region.name;
                  return Polygon(
                    points: [
                      r.bounds.southWest,
                      LatLng(r.bounds.north, r.bounds.west),
                      r.bounds.northEast,
                      LatLng(r.bounds.south, r.bounds.east),
                    ],
                    color: isCurrent
                        ? Colors.blue.withValues(alpha: 0.15)
                        : Colors.grey.withValues(alpha: 0.1),
                    borderColor: isCurrent
                        ? Colors.blue
                        : Colors.grey.withValues(alpha: 0.5),
                    borderStrokeWidth: isCurrent ? 3 : 1,
                  );
                }).toList(),
              ),
            ],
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
                    Text(
                      widget.region.name,
                      style: const TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.bold,
                      ),
                    ),
                    const SizedBox(height: 8),
                    Text("Boyut: ${widget.region.size}"),
                    const SizedBox(height: 4),
                    const Text(
                      "Bu alan çevrimdışı kullanım için hazır.",
                      textAlign: TextAlign.center,
                      style: TextStyle(color: Colors.grey, fontSize: 13),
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
}
