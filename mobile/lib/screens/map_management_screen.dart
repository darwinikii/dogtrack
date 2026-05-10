import 'package:flutter/material.dart';
import 'package:provider/provider.dart';
import '../controllers/map_region_controller.dart';
import '../models/offline_region.dart';
import 'area_selection_screen.dart';
import 'map_region_preview_screen.dart';
import '../services/offline_map_service.dart';

class MapManagementScreen extends StatefulWidget {
  const MapManagementScreen({super.key});

  @override
  State<MapManagementScreen> createState() => _MapManagementScreenState();
}

class _MapManagementScreenState extends State<MapManagementScreen> {
  bool _isCheckingConnectivity = false;

  @override
  void initState() {
    super.initState();
    Future.delayed(const Duration(milliseconds: 500), () {
      if (mounted) {
        context.read<MapRegionController>().refreshRegions();
      }
    });
  }

  @override
  Widget build(BuildContext context) {
    final controller = context.watch<MapRegionController>();

    return Scaffold(
      appBar: AppBar(
        title: const Text("Çevrimdışı Haritalar"),
        actions: [
          IconButton(
            icon: const Icon(Icons.refresh),
            onPressed: () => controller.refreshRegions(),
          ),
        ],
      ),
      body: controller.isLoading && controller.regions.isEmpty
          ? const Center(child: CircularProgressIndicator())
          : ListView(
              padding: const EdgeInsets.all(16),
              children: [
                Card(
                  color: Colors.blue.shade50,
                  margin: const EdgeInsets.only(bottom: 16),
                  shape: RoundedRectangleBorder(
                    borderRadius: BorderRadius.circular(12),
                    side: BorderSide(color: Colors.blue.shade200),
                  ),
                  child: const Padding(
                    padding: EdgeInsets.all(12),
                    child: Row(
                      children: [
                        Icon(Icons.info_outline, color: Colors.blue),
                        SizedBox(width: 12),
                        Expanded(
                          child: Text(
                            "Harita bölgelerini indirerek internet bağlantınız olmadığında da uygulamayı kullanmaya devam edebilirsiniz.",
                            style: TextStyle(fontSize: 13),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),

                if (controller.activeDownloads.isNotEmpty) ...[
                  const Text(
                    "Devam Eden İndirmeler",
                    style: TextStyle(fontSize: 18, fontWeight: FontWeight.bold),
                  ),
                  const SizedBox(height: 12),
                  ...controller.activeDownloads.entries.map((entry) {
                    return Card(
                      margin: const EdgeInsets.only(bottom: 16),
                      shape: RoundedRectangleBorder(
                        borderRadius: BorderRadius.circular(12),
                        side: const BorderSide(
                          color: Colors.orangeAccent,
                          width: 2,
                        ),
                      ),
                      child: Padding(
                        padding: const EdgeInsets.all(12.0),
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            Row(
                              mainAxisAlignment: MainAxisAlignment.spaceBetween,
                              children: [
                                Expanded(
                                  child: Text(
                                    entry.key,
                                    style: const TextStyle(
                                      fontWeight: FontWeight.bold,
                                      fontSize: 16,
                                    ),
                                  ),
                                ),
                                IconButton(
                                  icon: const Icon(
                                    Icons.cancel_outlined,
                                    color: Colors.red,
                                  ),
                                  onPressed: () =>
                                      controller.cancelDownload(entry.key),
                                ),
                              ],
                            ),
                            const SizedBox(height: 8),
                            LinearProgressIndicator(
                              value: entry.value,
                              backgroundColor: Colors.grey.shade200,
                              color: Colors.orangeAccent,
                              minHeight: 8,
                              borderRadius: BorderRadius.circular(4),
                            ),
                            const SizedBox(height: 8),
                            Text(
                              "İndiriliyor: %${(entry.value * 100).toStringAsFixed(1)}",
                              style: const TextStyle(
                                color: Colors.orange,
                                fontWeight: FontWeight.w500,
                              ),
                            ),
                          ],
                        ),
                      ),
                    );
                  }),
                  const Divider(height: 32),
                ],

                if (controller.regions.isEmpty &&
                    controller.activeDownloads.isEmpty)
                  const Center(
                    child: Padding(
                      padding: EdgeInsets.only(top: 100),
                      child: Column(
                        mainAxisAlignment: MainAxisAlignment.center,
                        children: [
                          Icon(
                            Icons.map_outlined,
                            size: 80,
                            color: Colors.grey,
                          ),
                          SizedBox(height: 16),
                          Text(
                            "Henüz indirilmiş harita bulunmuyor",
                            style: TextStyle(color: Colors.grey, fontSize: 16),
                          ),
                        ],
                      ),
                    ),
                  )
                else ...[
                  if (controller.regions.isNotEmpty)
                    const Text(
                      "Kayıtlı Bölgeler",
                      style: TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.bold,
                      ),
                    ),
                  const SizedBox(height: 12),
                  ...controller.regions.map(
                    (region) => _RegionCard(region: region),
                  ),
                ],
              ],
            ),
      floatingActionButton: FloatingActionButton.extended(
        onPressed: _isCheckingConnectivity ? null : () async {
          setState(() => _isCheckingConnectivity = true);
          try {
            final isOnline = await OfflineMapService.instance.checkConnectivity();
            if (!context.mounted) return;
            
            if (!isOnline) {
              ScaffoldMessenger.of(context).showSnackBar(
                const SnackBar(
                  content: Text("İnternet bağlantısı yok. Harita indirmek için lütfen internete bağlanın."),
                  backgroundColor: Colors.redAccent,
                ),
              );
              return;
            }
            
            if (!context.mounted) return;
            Navigator.push(
              context,
              MaterialPageRoute(
                builder: (context) => const AreaSelectionScreen(),
              ),
            );
          } finally {
            if (mounted) setState(() => _isCheckingConnectivity = false);
          }
        },
        icon: _isCheckingConnectivity 
            ? const SizedBox(width: 20, height: 20, child: CircularProgressIndicator(strokeWidth: 2, color: Colors.white))
            : const Icon(Icons.add),
        label: Text(_isCheckingConnectivity ? "Kontrol ediliyor..." : "Yeni Bölge İndir"),
      ),
    );
  }
}

class _RegionCard extends StatelessWidget {
  final OfflineRegion region;
  const _RegionCard({required this.region});

  @override
  Widget build(BuildContext context) {
    final controller = context.watch<MapRegionController>();
    final isSelected = controller.selectedRegionBounds == region.bounds;

    return Card(
      margin: const EdgeInsets.only(bottom: 16),
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(12),
        side: BorderSide(
          color: isSelected ? Colors.blue : Colors.grey.shade200,
          width: isSelected ? 2 : 1,
        ),
      ),
      child: ListTile(
        contentPadding: const EdgeInsets.symmetric(horizontal: 16, vertical: 8),
        leading: Container(
          padding: const EdgeInsets.all(8),
          decoration: BoxDecoration(
            color: isSelected
                ? Colors.blue.withValues(alpha: 0.1)
                : Colors.grey.shade100,
            shape: BoxShape.circle,
          ),
          child: Icon(
            Icons.map,
            color: isSelected ? Colors.blue : Colors.blueGrey,
          ),
        ),
        title: Text(
          region.name,
          style: const TextStyle(fontWeight: FontWeight.bold, fontSize: 16),
        ),
        subtitle: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const SizedBox(height: 4),
            Text("Kaynak: ${region.provider.displayName}"),
            Text("Boyut: ${region.size}"),
            Text("Zoom: ${region.minZoom}-${region.maxZoom}"),
          ],
        ),
        trailing: IconButton(
          icon: const Icon(Icons.delete_outline, color: Colors.redAccent),
          onPressed: () => _confirmDelete(context, controller, region),
        ),
        onTap: () {
          Navigator.push(
            context,
            MaterialPageRoute(
              builder: (context) => MapRegionPreviewScreen(region: region),
            ),
          );
        },
      ),
    );
  }

  void _confirmDelete(
    BuildContext context,
    MapRegionController controller,
    OfflineRegion region,
  ) {
    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text("Bölgeyi Sil"),
        content: Text(
          "'${region.name}' bölgesini ve tüm harita verilerini silmek istediğinize emin misiniz?",
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text("İptal"),
          ),
          TextButton(
            onPressed: () {
              controller.deleteRegion(region);
              if (context.mounted) Navigator.pop(context);
            },
            child: const Text("Sil", style: TextStyle(color: Colors.red)),
          ),
        ],
      ),
    );
  }
}
