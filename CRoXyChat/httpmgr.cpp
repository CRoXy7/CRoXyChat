#include "httpmgr.h"
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>

HttpMgr::~HttpMgr()
{

}

HttpMgr::HttpMgr()
{
    //连接http请求和完成信号，信号槽机制保证队列消费
    connect(this, &HttpMgr::sig_http_finish, this, &HttpMgr::slot_http_finish);
}

void HttpMgr::PostHttpReq(QUrl url, QJsonObject json, ReqId req_id, Modules mod) {
    // 1. 准备请求数据
    QByteArray data = QJsonDocument(json).toJson();
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    // 2. 发送请求
    QNetworkReply* reply = _manager.post(request, data);
    qDebug().nospace()
        << "[Req " << req_id << "] "
        << QDateTime::currentDateTime().toString("hh:mm:ss.zzz")
        << " Sending to: " << url.toString();

    // 3. 设置动态超时（验证码请求60秒，其他30秒）
    QTimer* timer = new QTimer(this);
    timer->setSingleShot(true);
    int timeout = (req_id == ID_GET_VARIFY_CODE) ? 60000 : 30000;
    _timeoutTimers[reply] = timer;

    // 4. 超时处理
    connect(timer, &QTimer::timeout, [this, reply, req_id, mod]() {
        if (reply->isRunning()) {
            qDebug() << "[Timeout] Req" << req_id << "exceeded timeout";
            reply->abort();
            _timeoutTimers.remove(reply);
            emit sig_http_finish(req_id, "", ErrorCodes::ERR_TIMEOUT, mod);
        }
    });
    timer->start(timeout);

    // 5. 请求完成处理
    QElapsedTimer perfTimer;
    perfTimer.start();

    connect(reply, &QNetworkReply::finished, [this, reply, req_id, mod, perfTimer]() {
        // 清理定时器
        if (_timeoutTimers.contains(reply)) {
            _timeoutTimers.take(reply)->deleteLater();
        }

        // 记录性能数据
        qint64 elapsed = perfTimer.elapsed();
        qDebug().nospace() << "[Resp " << req_id << "] "
                           << elapsed << "ms "
                           << reply->errorString();

        // 处理响应
        QJsonParseError parseErr;
        QJsonDocument doc;

        if (reply->error() == QNetworkReply::OperationCanceledError) {
            emit sig_http_finish(req_id, "", ErrorCodes::ERR_TIMEOUT, mod);
        }
        else if (reply->error() != QNetworkReply::NoError) {
            QString err = QString("[%1] %2").arg(reply->error()).arg(reply->errorString());
            emit sig_http_finish(req_id, err, ErrorCodes::ERR_NETWORK, mod);
        }
        else {
            doc = QJsonDocument::fromJson(reply->readAll(), &parseErr);
            if (parseErr.error == QJsonParseError::NoError) {
                emit sig_http_finish(req_id, doc.toJson(), ErrorCodes::SUCCESS, mod);
            } else {
                QString err = QString("JSON error at %1: %2")
                .arg(parseErr.offset)
                    .arg(parseErr.errorString());
                emit sig_http_finish(req_id, err, ErrorCodes::ERR_JSON, mod);
            }
        }
        reply->deleteLater();
    });
}


void HttpMgr::slot_http_finish(ReqId id, QString res, ErrorCodes err, Modules mod)
{
    if(mod == Modules::REGISTERMOD){
        //发送信号通知指定模块http响应结束
        emit sig_reg_mod_finish(id, res, err);
    }
    if(mod == Modules::RESETMOD){
        //发送信号通知指定模块http响应结束
        emit sig_reset_mod_finish(id, res, err);
    }
    if(mod == Modules::LOGINMOD){
        emit sig_login_mod_finish(id,res,err);
    }

}
