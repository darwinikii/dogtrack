import 'package:flutter/material.dart';
import 'package:provider/provider.dart';
import 'package:flutter_map/flutter_map.dart';
import '../controllers/map_region_controller.dart';
import '../screens/map_region_preview_screen.dart';
import '../services/offline_map_service.dart';

class MapManagementPanel extends StatelessWidget {
  final MapController mapController;
  const MapManagementPanel({super.key, required this.mapController});

  @override
  Widget build(BuildContext context) {
    final regionController = context.watch<MapRegionController>();

    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 20, vertical: 24),
      decoration: const BoxDecoration(
        color: Colors.white,
        borderRadius: BorderRadius.vertical(top: Radius.circular(28)),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            mainAxisAlignment: MainAxisAlignment.spaceBetween,
            children: [
              const Text(
                "Harita Yönetimi",
                style: TextStyle(fontSize: 22, fontWeight: FontWeight.bold),
              ),
              IconButton(
                onPressed: () => _showDownloadDialog(context),
                icon: const Icon(
                  Icons.add_location_alt,
                  color: Colors.blue,
                  size: 32,
                ),
              ),
            ],
          ),
          const SizedBox(height: 8),
          const Text(
            "İndirilen bölgelerinizi buradan yönetebilir veya yeni bir bölgeyi çevrimdışı kullanım için kaydedebilirsiniz.",
            style: TextStyle(color: Colors.grey, fontSize: 13),
          ),
          const Divider(height: 32),
          Expanded(
            child:
                (regionController.regions.isEmpty &&
                    regionController.activeDownloads.isEmpty)
                ? const Center(
                    child: Column(
                      mainAxisAlignment: MainAxisAlignment.center,
                      children: [
                        Icon(Icons.map_outlined, size: 64, color: Colors.grey),
                        SizedBox(height: 16),
                        Text(
                          "Henüz indirilmiş bir bölge bulunmuyor.",
                          style: TextStyle(color: Colors.grey),
                        ),
                      ],
                    ),
                  )
                : ListView(
                    children: [
                      ...regionController.activeDownloads.entries.map((entry) {
                        return Card(
                          margin: const EdgeInsets.only(bottom: 12),
                          shape: RoundedRectangleBorder(
                            borderRadius: BorderRadius.circular(16),
                            side: const BorderSide(color: Colors.orangeAccent),
                          ),
                          child: Column(
                            children: [
                              ListTile(
                                contentPadding: const EdgeInsets.symmetric(
                                  horizontal: 16,
                                  vertical: 8,
                                ),
                                title: Text(
                                  entry.key,
                                  style: const TextStyle(
                                    fontWeight: FontWeight.bold,
                                  ),
                                ),
                                subtitle: Text(
                                  "İndiriliyor: %${(entry.value * 100).toStringAsFixed(1)}",
                                ),
                                leading: const CircleAvatar(
                                  backgroundColor: Colors.orangeAccent,
                                  child: Icon(
                                    Icons.downloading,
                                    color: Colors.white,
                                  ),
                                ),
                                trailing: IconButton(
                                  icon: const Icon(
                                    Icons.cancel_outlined,
                                    color: Colors.redAccent,
                                  ),
                                  onPressed: () => regionController
                                      .cancelDownload(entry.key),
                                ),
                              ),
                              Padding(
                                padding: const EdgeInsets.fromLTRB(
                                  16,
                                  0,
                                  16,
                                  12,
                                ),
                                child: LinearProgressIndicator(
                                  value: entry.value,
                                  backgroundColor: Colors.grey.shade200,
                                  color: Colors.orangeAccent,
                                ),
                              ),
                            ],
                          ),
                        );
                      }),
                      ...regionController.regions.map((region) {
                        final isSelected =
                            regionController.selectedRegionBounds ==
                            region.bounds;
                        return Card(
                          margin: const EdgeInsets.only(bottom: 12),
                          elevation: isSelected ? 4 : 0,
                          shape: RoundedRectangleBorder(
                            borderRadius: BorderRadius.circular(16),
                            side: BorderSide(
                              color: isSelected
                                  ? Colors.blue
                                  : Colors.grey.shade200,
                            ),
                          ),
                          color: isSelected
                              ? Colors.blue.shade50
                              : Colors.white,
                          child: ListTile(
                            contentPadding: const EdgeInsets.symmetric(
                              horizontal: 16,
                              vertical: 8,
                            ),
                            title: Text(
                              region.name,
                              style: const TextStyle(
                                fontWeight: FontWeight.bold,
                              ),
                            ),
                            subtitle: Text("Boyut: ${region.size}"),
                            leading: CircleAvatar(
                              backgroundColor: isSelected
                                  ? Colors.blue
                                  : Colors.grey.shade100,
                              child: Icon(
                                Icons.map,
                                color: isSelected
                                    ? Colors.white
                                    : Colors.blueGrey,
                              ),
                            ),
                            trailing: IconButton(
                              icon: const Icon(
                                Icons.delete_outline,
                                color: Colors.redAccent,
                              ),
                              onPressed: () =>
                                  regionController.deleteRegion(region),
                            ),
                            onTap: () {
                              Navigator.push(
                                context,
                                MaterialPageRoute(
                                  builder: (context) =>
                                      MapRegionPreviewScreen(region: region),
                                ),
                              );
                            },
                          ),
                        );
                      }),
                    ],
                  ),
          ),
        ],
      ),
    );
  }

  void _showDownloadDialog(BuildContext context) {
    if (!OfflineMapService.instance.isSupported) {
      ScaffoldMessenger.of(context).showSnackBar(
        const SnackBar(content: Text("Bu platformda harita indirme desteklenmiyor.")),
      );
      return;
    }

    final TextEditingController nameController = TextEditingController();
    final scaffoldMessenger = ScaffoldMessenger.of(context);
    final mapRegionController = context.read<MapRegionController>();

    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text("Bölgeyi İndir"),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const Text(
              "Haritadaki görünür bölge tüm yakınlaştırma seviyeleriyle (1-16) indirilecektir.",
            ),
            const SizedBox(height: 16),
            TextField(
              controller: nameController,
              decoration: const InputDecoration(
                labelText: "Bölge Adı",
                hintText: "Örn: Av Sahası 1",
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
            onPressed: () async {
              final name = nameController.text.trim();
              if (name.isEmpty) return;
              Navigator.pop(context);
              _startDownload(scaffoldMessenger, mapRegionController, name);
            },
            child: const Text("İndirmeyi Başlat"),
          ),
        ],
      ),
    );
  }

  Future<void> _startDownload(
    ScaffoldMessengerState scaffoldMessenger,
    MapRegionController controller,
    String name,
  ) async {
    final bounds = mapController.camera.visibleBounds;
    final provider = controller.selectedProvider;

    scaffoldMessenger.showSnackBar(
      SnackBar(content: Text('"$name" (${provider.displayName}) indiriliyor...')),
    );

    controller.startDownload(name);

    await OfflineMapService.instance.downloadRegion(
      name: name,
      bounds: bounds,
      provider: provider,
      onProgress: (progress) {
        controller.updateDownloadProgress(name, progress);
      },
      onComplete: () {
        controller.completeDownload(name);
        controller.registerRegion(name);

        scaffoldMessenger.showSnackBar(
          const SnackBar(
            content: Text('İndirme tamamlandı'),
            backgroundColor: Colors.green,
          ),
        );
      },
      onError: (e) {
        controller.completeDownload(name);
        scaffoldMessenger.showSnackBar(
          SnackBar(content: Text('Hata: $e'), backgroundColor: Colors.red),
        );
      },
    );
  }
}
