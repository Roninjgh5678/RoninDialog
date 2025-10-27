import { promptAction } from '@kit.ArkUI';

/**
 * @author : Ronin
 * 描述 :日志的工具类
 * 主要功能 :打印日志
 * 维护人员 :Ronin
 */
export class Timber {
  static G_AjaxApiShequ = true

  public static init() {
    Timber.G_AjaxApiShequ = true
  }

  /**
   * 打印error级别的日志
   * @param message 日志内容
   * @param isToast 是否显示Toast提示
   */
  public static e(message: string | boolean | number | object, isToast: boolean = false) {
    if (Timber.G_AjaxApiShequ) {
      let str = ''
      if (message == undefined) {
        str += '打印内容为空(undefined)'
      } else if (typeof message == 'string' || typeof message == 'boolean' || typeof message == 'number') {
        str += message
      } else if (typeof message == 'object') {
        str += JSON.stringify(message)
      } else {
        str += '打印内容类型: ' + (typeof message)
      }
      console.error("C4: Ronin " + str)
      if (isToast) {
        promptAction.showToast({
          message: str,
          duration: 9000,
        });
      }
    }
  }
}