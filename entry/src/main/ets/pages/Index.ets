import testNapi from 'libentry.so'
import hilog from '@ohos.hilog'
import { Timber } from '../utils/Timber'

// 进度信息接口
interface ProgressInfo {
  downloaded: number  // 已下载字节数
  total: number       // 总字节数
  percent: number     // 下载百分比 (0-100)
}

// 下载状态枚举
enum DownloadState {
  IDLE = 0,
  RUNNING = 1,
  PAUSED = 2,
  CANCELLED = 3
}

@Entry
@Component
struct Index {
  @State downloadProgress: number = 0
  @State downloadStatus: string = '等待下载'
  @State downloadedSize: string = '0 MB'
  @State totalSize: string = '0 MB'
  @State isPaused: boolean = false
  @State isDownloading: boolean = false

  // 当前下载任务ID
  private currentDownloadId: string = ''

  build() {
    Column({ space: 20 }) {
      Text('文件下载示例(支持暂停/继续)')
        .fontSize(24)
        .fontWeight(FontWeight.Bold)

      // 进度显示
      Text(`下载状态: ${this.downloadStatus}`)
        .fontSize(16)

      Text(`进度: ${this.downloadProgress}%`)
        .fontSize(18)
        .fontColor(Color.Blue)

      Text(`已下载: ${this.downloadedSize} / ${this.totalSize}`)
        .fontSize(14)

      // 进度条
      Progress({ value: this.downloadProgress, total: 100, type: ProgressType.Linear })
        .width('80%')
        .height(20)

      // 按钮组
      Row({ space: 10 }) {
        // 开始/继续下载按钮
        Button(this.isPaused ? '继续下载' : '开始下载')
          .onClick(() => {
            if (this.isPaused) {
              this.resumeDownload()
            } else {
              this.startDownload()
            }
          })
          .enabled(!this.isDownloading || this.isPaused)
          .width('30%')

        // 暂停按钮
        Button('暂停')
          .onClick(() => {
            this.pauseDownload()
          })
          .enabled(this.isDownloading && !this.isPaused)
          .width('30%')
          .backgroundColor(Color.Orange)

        // 取消按钮
        Button('取消')
          .onClick(() => {
            this.cancelDownload()
          })
          .enabled(this.isDownloading)
          .width('30%')
          .backgroundColor(Color.Red)
      }
      .width('100%')
      .justifyContent(FlexAlign.Center)

      // 清除记录按钮
      Button('清除记录')
        .onClick(() => {
          this.clearDownload()
        })
        .enabled(!this.isDownloading)
        .width('60%')
        .backgroundColor(Color.Gray)

      // 查询状态按钮
      Button('查询下载状态')
        .onClick(() => {
          this.checkDownloadStatus()
        })
        .width('60%')
        .backgroundColor('#4CAF50')

    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .padding(20)
  }

  // 字节转换为MB
  private bytesToMB(bytes: number): string {
    return (bytes / (1024 * 1024)).toFixed(2)
  }

  // 生成下载ID
  private generateDownloadId(): string {
    return 'download_' + Date.now()
  }

  // 开始下载
  private async startDownload() {
    try {
      // 重置状态
      this.downloadProgress = 0
      this.downloadStatus = '正在下载...'
      this.downloadedSize = '0 MB'
      this.totalSize = '0 MB'
      this.isPaused = false
      this.isDownloading = true

      // 生成新的下载ID
      this.currentDownloadId = this.generateDownloadId()

      // 下载URL和保存路径
      const url = 'http://updates-http.cdn-apple.com/2019WinterFCS/fullrestores/041-39257/32129B6C-292C-11E9-9E72-4511412B0A59/iPhone_4.7_12.1.4_16D57_Restore.ipsw'
      const context = this.getUIContext().getHostContext()
      const filePath = context?.filesDir + `/download_file.zip`

      Timber.e( 'Download'+`开始下载,ID: ${this.currentDownloadId}`)

      // 进度回调函数
      const progressCallback = (progress: ProgressInfo) => {
        Timber.e( 'Download'+ `Progress: ${progress.percent}%`)

        // 更新UI状态
        this.downloadProgress = progress.percent
        this.downloadedSize = this.bytesToMB(progress.downloaded) + ' MB'
        this.totalSize = this.bytesToMB(progress.total) + ' MB'
      }

      // 调用下载函数,传入下载ID和进度回调
      const result = await testNapi.downloadFile(
        this.currentDownloadId,
        url,
        filePath,
        progressCallback
      )

      Timber.e( 'Download'+ `Result: ${result}`)
      this.downloadStatus = '下载完成'
      this.isDownloading = false
      this.isPaused = false

    } catch (error) {
      hilog.error(0x0000, 'Download', `Error: ${error}`)
      this.downloadStatus = `下载失败: ${error}`
      this.isDownloading = false
      this.isPaused = false
    }
  }

  // 暂停下载
  private pauseDownload() {
    if (this.currentDownloadId) {
      const success = testNapi.pauseDownload(this.currentDownloadId)
      if (success) {
        this.isPaused = true
        this.downloadStatus = '下载已暂停'
        Timber.e( 'Download'+ '下载已暂停')
      } else {
        Timber.e( 'Download'+ '暂停下载失败')
      }
    }
  }

  // 继续下载
  private resumeDownload() {
    if (this.currentDownloadId) {
      const success = testNapi.resumeDownload(this.currentDownloadId)
      if (success) {
        this.isPaused = false
        this.downloadStatus = '正在下载...'
        Timber.e( 'Download'+ '下载已继续')
      } else {
        Timber.e( 'Download'+ '继续下载失败')
      }
    }
  }

  // 取消下载
  private cancelDownload() {
    if (this.currentDownloadId) {
      const success = testNapi.cancelDownload(this.currentDownloadId)
      if (success) {
        this.downloadStatus = '下载已取消'
        this.isDownloading = false
        this.isPaused = false
        Timber.e( 'Download'+ '下载已取消')
      } else {
        Timber.e( 'Download'+ '取消下载失败')
      }
    }
  }

  // 清除下载记录
  private clearDownload() {
    if (this.currentDownloadId) {
      const success = testNapi.clearDownload(this.currentDownloadId)
      if (success) {
        this.downloadStatus = '记录已清除'
        this.downloadProgress = 0
        this.downloadedSize = '0 MB'
        this.totalSize = '0 MB'
        this.currentDownloadId = ''
        Timber.e( 'Download'+ '下载记录已清除')
      } else {
        Timber.e( 'Download'+ '清除记录失败(可能正在下载中)')
      }
    }
  }

  // 查询下载状态
  private checkDownloadStatus() {
    if (this.currentDownloadId) {
      const status = testNapi.getDownloadStatus(this.currentDownloadId)

      if (status.exists) {
        const stateStr = this.getStateString(status.state!)
        const downloaded = this.bytesToMB(status.downloaded!) + ' MB'
        const total = this.bytesToMB(status.total!) + ' MB'

        const statusMsg = `状态: ${stateStr}\n已下载: ${downloaded} / ${total}`
        Timber.e( 'Download'+ statusMsg)

        AlertDialog.show({
          title: '下载状态',
          message: statusMsg,
          confirm: {
            value: '确定',
            action: () => {}
          }
        })
      } else {
        Timber.e( 'Download'+ '下载不存在')
        AlertDialog.show({
          title: '下载状态',
          message: '当前没有活动的下载任务',
          confirm: {
            value: '确定',
            action: () => {}
          }
        })
      }
    } else {
      AlertDialog.show({
        title: '下载状态',
        message: '请先开始下载',
        confirm: {
          value: '确定',
          action: () => {}
        }
      })
    }
  }

  // 获取状态字符串
  private getStateString(state: number): string {
    switch (state) {
      case DownloadState.IDLE:
        return '空闲'
      case DownloadState.RUNNING:
        return '运行中'
      case DownloadState.PAUSED:
        return '已暂停'
      case DownloadState.CANCELLED:
        return '已取消'
      default:
        return '未知'
    }
  }

  // ========== 以下是一些使用示例 ==========

  // 示例1: 简单下载(不带进度回调)
  private async simpleDownload() {
    try {
      const downloadId = this.generateDownloadId()
      const url = 'https://example.com/file.zip'
      const context = this.getUIContext().getHostContext()
      const filePath = context?.filesDir + '/simple_file.zip'

      // 不传第四个参数,没有进度回调
      const result = await testNapi.downloadFile(downloadId, url, filePath)
      Timber.e( 'Download'+ `Result: ${result}`)

    } catch (error) {
      hilog.error(0x0000, 'Download', `Error: ${error}`)
    }
  }

  // 示例2: 断点续传
  private async resumableDownload() {
    try {
      // 使用固定的下载ID,这样可以在下次启动时继续下载
      const downloadId = 'my_persistent_download'
      const url = 'https://example.com/large_file.zip'
      const context = this.getUIContext().getHostContext()
      const filePath = context?.filesDir + '/resumable_file.zip'

      // 如果之前下载过,会自动从断点继续
      await testNapi.downloadFile(
        downloadId,
        url,
        filePath,
        (progress: ProgressInfo) => {
          console.log(`下载进度: ${progress.percent}%`)
        }
      )

    } catch (error) {
      hilog.error(0x0000, 'Download', `Error: ${error}`)
    }
  }

  // 示例3: 多个下载任务管理
  private downloadTask1Id: string = ''
  private downloadTask2Id: string = ''

  private async multipleDownloads() {
    // 启动第一个下载
    this.downloadTask1Id = 'task1_' + Date.now()
    const context = this.getUIContext().getHostContext()

    testNapi.downloadFile(
      this.downloadTask1Id,
      'https://example.com/file1.zip',
      context?.filesDir + '/file1.zip',
      (progress) => {
        console.log(`任务1进度: ${progress.percent}%`)
      }
    ).then(() => {
      console.log('任务1完成')
    }).catch(() => {
    })

    // 启动第二个下载
    this.downloadTask2Id = 'task2_' + Date.now()
    testNapi.downloadFile(
      this.downloadTask2Id,
      'https://example.com/file2.zip',
      context?.filesDir + '/file2.zip',
      (progress) => {
        console.log(`任务2进度: ${progress.percent}%`)
      }
    ).then(() => {
      console.log('任务2完成')
    }).catch(() => {
    })

    // 可以分别控制两个下载
    // testNapi.pauseDownload(this.downloadTask1Id)
    // testNapi.resumeDownload(this.downloadTask2Id)
  }
}
