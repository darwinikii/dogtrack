import 'package:flutter/material.dart';
import 'package:provider/provider.dart';
import 'package:flutter_map/flutter_map.dart';
import 'package:latlong2/latlong.dart';
import 'controllers/bluetooth_controller.dart';
import 'controllers/location_controller.dart';
import 'controllers/map_region_controller.dart';
import 'services/offline_map_service.dart';
import 'services/map_tile_manager_service.dart';
import 'widgets/info_panel.dart';
import 'widgets/radar_widget.dart';
import 'widgets/bluetooth_device_selector.dart';
import 'screens/map_management_screen.dart';
import 'models/map_provider.dart';

void main() async {
  WidgetsFlutterBinding.ensureInitialized();

  await OfflineMapService.instance.initialize();

  runApp(
    MultiProvider(
      providers: [
        ChangeNotifierProvider(create: (_) => BluetoothController()),
        ChangeNotifierProvider(create: (_) => LocationController()),
        ChangeNotifierProvider(create: (_) => MapRegionController()),
      ],
      child: const MyApp(),
    ),
  );
}

class MyApp extends StatelessWidget {
  const MyApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Av Takip',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(
        colorScheme: ColorScheme.fromSeed(
          seedColor: Colors.blue,
          primary: Colors.blue,
        ),
        useMaterial3: true,
      ),
      home: const TrackerHomePage(),
    );
  }
}

class TrackerHomePage extends StatefulWidget {
  const TrackerHomePage({super.key});

  @override
  State<TrackerHomePage> createState() => _TrackerHomePageState();
}

class _TrackerHomePageState extends State<TrackerHomePage> {
  final MapController _mapController = MapController();
  bool _showLogs = false;

  @override
  Widget build(BuildContext context) {
    final locProvider = context.read<LocationController>();
    LatLng initialCenter =
        locProvider.userPosition ?? const LatLng(39.9334, 32.8597);

    return Scaffold(
      body: Stack(
        children: [
          RepaintBoundary(
            child: FlutterMap(
              mapController: _mapController,
              options: MapOptions(
                initialCenter: initialCenter,
                initialZoom: 6,
                interactionOptions: const InteractionOptions(
                  flags: InteractiveFlag.all & ~InteractiveFlag.rotate,
                ),
              ),
              children: [
                Consumer<MapRegionController>(
                  builder: (context, regionController, _) {
                    return MapTileManagerService.getTileLayer(
                      provider: regionController.selectedProvider,
                      additionalStores: [
                        ...regionController.regions.map((r) => r.name),
                      ],
                    );
                  },
                ),
                Consumer<MapRegionController>(
                  builder: (context, regionController, _) {
                    if (regionController.selectedRegionBounds == null) {
                      return const SizedBox.shrink();
                    }
                    return PolygonLayer(
                      polygons: [
                        Polygon(
                          points: [
                            regionController.selectedRegionBounds!.southWest,
                            LatLng(
                              regionController.selectedRegionBounds!.north,
                              regionController.selectedRegionBounds!.west,
                            ),
                            regionController.selectedRegionBounds!.northEast,
                            LatLng(
                              regionController.selectedRegionBounds!.south,
                              regionController.selectedRegionBounds!.east,
                            ),
                          ],
                          color: Colors.blue.withValues(alpha: 0.15),
                          borderColor: Colors.blue,
                          borderStrokeWidth: 3,
                        ),
                      ],
                    );
                  },
                ),
                Consumer2<LocationController, BluetoothController>(
                  builder: (context, loc, bt, _) {
                    return MarkerLayer(
                      markers: [
                        if (loc.userPosition != null)
                          Marker(
                            point: loc.userPosition!,
                            width: 20,
                            height: 20,
                            child: Container(
                              decoration: BoxDecoration(
                                color: Colors.blue,
                                shape: BoxShape.circle,
                                border: Border.all(
                                  color: Colors.white,
                                  width: 2,
                                ),
                              ),
                            ),
                          ),
                        if (bt.dogGps != null)
                          Marker(
                            point: LatLng(bt.dogGps!.lat, bt.dogGps!.lon),
                            width: 30,
                            height: 30,
                            child: const Center(
                              child: Text("🐕", style: TextStyle(fontSize: 24)),
                            ),
                          ),
                      ],
                    );
                  },
                ),
              ],
            ),
          ),
          Positioned(
            top: 50,
            left: 20,
            child: Row(
              children: [
                Container(
                  decoration: BoxDecoration(
                    color: Colors.white.withValues(alpha: 0.9),
                    shape: BoxShape.circle,
                    boxShadow: [
                      BoxShadow(
                        color: Colors.black.withValues(alpha: 0.1),
                        blurRadius: 8,
                      ),
                    ],
                  ),
                  child: Consumer2<MapRegionController, BluetoothController>(
                    builder: (context, regionController, bt, _) {
                      return PopupMenuButton<String>(
                        icon: const Icon(
                          Icons.settings,
                          color: Colors.blueGrey,
                        ),
                        onSelected: (value) async {
                          if (value == 'map') {
                            final result = await Navigator.push<LatLngBounds>(
                              context,
                              MaterialPageRoute(
                                builder: (context) =>
                                    const MapManagementScreen(),
                              ),
                            );
                            if (result != null) {
                              _mapController.move(result.center, 12);
                            }
                          } else if (value == 'logs') {
                            setState(() => _showLogs = !_showLogs);
                          } else if (value == 'bluetooth') {
                            if (bt.isConnected) {
                              bt.disconnect();
                            } else {
                              showDialog(
                                context: context,
                                builder: (context) =>
                                    const BluetoothDeviceSelector(),
                              );
                            }
                          }
                        },
                        itemBuilder: (context) => [
                          if (regionController.activeDownloads.isNotEmpty) ...[
                            ...regionController.activeDownloads.entries.map((
                              entry,
                            ) {
                              final progress = entry.value;
                              return PopupMenuItem(
                                enabled: false,
                                child: Column(
                                  crossAxisAlignment: CrossAxisAlignment.start,
                                  children: [
                                    Text(
                                      "${entry.key} indiriliyor...",
                                      style: const TextStyle(
                                        fontSize: 12,
                                        fontWeight: FontWeight.bold,
                                        color: Colors.blue,
                                      ),
                                    ),
                                    const SizedBox(height: 4),
                                    LinearProgressIndicator(
                                      value: progress,
                                      backgroundColor: Colors.grey.shade200,
                                      color: Colors.blue,
                                      minHeight: 4,
                                    ),
                                    const SizedBox(height: 2),
                                    Text(
                                      "%${(progress * 100).toStringAsFixed(0)}",
                                      style: const TextStyle(
                                        fontSize: 10,
                                        color: Colors.grey,
                                      ),
                                    ),
                                    const Divider(),
                                  ],
                                ),
                              );
                            }),
                          ],
                          PopupMenuItem(
                            value: 'bluetooth',
                            child: Row(
                              children: [
                                Icon(
                                  bt.isConnected
                                      ? Icons.bluetooth_connected
                                      : Icons.bluetooth,
                                  size: 20,
                                  color: bt.isConnected
                                      ? Colors.blue
                                      : Colors.grey,
                                ),
                                const SizedBox(width: 12),
                                Text(
                                  bt.isConnected
                                      ? "Bağlantıyı Kes"
                                      : (bt.status == "Bağlantı Yok"
                                            ? "Cihaza Bağlan"
                                            : bt.status),
                                ),
                              ],
                            ),
                          ),
                          const PopupMenuItem(
                            value: 'map',
                            child: Row(
                              children: [
                                Icon(Icons.map, size: 20, color: Colors.blue),
                                SizedBox(width: 12),
                                Text("Harita Yönetimi"),
                              ],
                            ),
                          ),
                          PopupMenuItem(
                            value: 'logs',
                            child: Row(
                              children: [
                                Icon(
                                  _showLogs ? Icons.close : Icons.terminal,
                                  size: 20,
                                  color: Colors.black87,
                                ),
                                SizedBox(width: 12),
                                Text(
                                  _showLogs
                                      ? "Logları Gizle"
                                      : "Logları Göster",
                                ),
                              ],
                            ),
                          ),
                        ],
                      );
                    },
                  ),
                ),
                const SizedBox(width: 12),
                Container(
                  decoration: BoxDecoration(
                    color: Colors.white.withValues(alpha: 0.9),
                    shape: BoxShape.circle,
                    boxShadow: [
                      BoxShadow(
                        color: Colors.black.withValues(alpha: 0.1),
                        blurRadius: 8,
                      ),
                    ],
                  ),
                  child: Consumer<MapRegionController>(
                    builder: (context, regionController, _) {
                      return PopupMenuButton<MapProvider>(
                        icon: const Icon(
                          Icons.layers,
                          color: Colors.blueGrey,
                        ),
                        onSelected: (p) => regionController.setProvider(p),
                        itemBuilder: (context) => MapProvider.values
                            .map((p) => PopupMenuItem(
                                  value: p,
                                  child: Row(
                                    children: [
                                      Icon(
                                        Icons.layers,
                                        size: 20,
                                        color: regionController
                                                    .selectedProvider ==
                                                p
                                            ? Colors.blue
                                            : Colors.grey,
                                      ),
                                      const SizedBox(width: 12),
                                      Text(
                                        p.displayName,
                                        style: TextStyle(
                                          color: regionController
                                                      .selectedProvider ==
                                                  p
                                              ? Colors.blue
                                              : Colors.black87,
                                          fontWeight: regionController
                                                      .selectedProvider ==
                                                  p
                                              ? FontWeight.bold
                                              : FontWeight.normal,
                                        ),
                                      ),
                                    ],
                                  ),
                                ))
                            .toList(),
                      );
                    },
                  ),
                ),
              ],
            ),
          ),
          const Positioned(top: 50, right: 20, child: RadarWidget()),
          if (_showLogs)
            Positioned(
              bottom: 100,
              left: 10,
              right: 10,
              child: Consumer<BluetoothController>(
                builder: (context, bt, _) {
                  return Container(
                    height: 200,
                    padding: const EdgeInsets.all(8),
                    decoration: BoxDecoration(
                      color: Colors.black.withValues(alpha: 0.85),
                      borderRadius: BorderRadius.circular(10),
                    ),
                    child: Column(
                      children: [
                        Row(
                          mainAxisAlignment: MainAxisAlignment.spaceBetween,
                          children: [
                            const Text(
                              "Sistem Logları",
                              style: TextStyle(
                                color: Colors.green,
                                fontWeight: FontWeight.bold,
                              ),
                            ),
                            IconButton(
                              icon: const Icon(
                                Icons.delete_sweep,
                                color: Colors.redAccent,
                                size: 20,
                              ),
                              onPressed: () => bt.clearLogs(),
                            ),
                          ],
                        ),
                        Expanded(
                          child: ListView.builder(
                            itemCount: bt.logs.length,
                            itemBuilder: (context, index) => Text(
                              bt.logs[index],
                              style: const TextStyle(
                                color: Colors.white,
                                fontSize: 11,
                                fontFamily: 'monospace',
                              ),
                            ),
                          ),
                        ),
                      ],
                    ),
                  );
                },
              ),
            ),
          Positioned(
            bottom: 40,
            left: 0,
            right: 0,
            child: Center(
              child: ElevatedButton(
                onPressed: () {
                  showModalBottomSheet(
                    context: context,
                    isScrollControlled: true,
                    backgroundColor: Colors.white,
                    shape: const RoundedRectangleBorder(
                      borderRadius: BorderRadius.vertical(
                        top: Radius.circular(20),
                      ),
                    ),
                    builder: (context) => const FractionallySizedBox(
                      heightFactor: 0.7,
                      child: InfoPanel(),
                    ),
                  );
                },
                style: ElevatedButton.styleFrom(
                  backgroundColor: Colors.black.withValues(alpha: 0.8),
                  padding: const EdgeInsets.symmetric(
                    horizontal: 30,
                    vertical: 12,
                  ),
                  shape: RoundedRectangleBorder(
                    borderRadius: BorderRadius.circular(25),
                  ),
                ),
                child: const Text(
                  "Verileri Gör",
                  style: TextStyle(color: Colors.white),
                ),
              ),
            ),
          ),
        ],
      ),
    );
  }
}
