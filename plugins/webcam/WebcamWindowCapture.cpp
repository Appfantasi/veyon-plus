#include "WebcamWindowCapture.h"

#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <future>
#include <string>
#include <stdexcept>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

namespace
{
using winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool;
using winrt::Windows::Graphics::Capture::GraphicsCaptureItem;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;
using ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;

winrt::com_ptr<IDXGIAdapter1> webcamWgcAdapterForWindow(HWND window)
{
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
    if (!monitor)
    {
        throw std::runtime_error("Impossibile identificare il monitor della finestra.");
    }

    winrt::com_ptr<IDXGIFactory1> factory;
    winrt::check_hresult(CreateDXGIFactory1(
        winrt::guid_of<IDXGIFactory1>(), factory.put_void()));

    for (UINT adapterIndex = 0;; ++adapterIndex)
    {
        winrt::com_ptr<IDXGIAdapter1> adapter;
        const HRESULT adapterResult = factory->EnumAdapters1(adapterIndex, adapter.put());
        if (adapterResult == DXGI_ERROR_NOT_FOUND)
        {
            break;
        }
        winrt::check_hresult(adapterResult);

        for (UINT outputIndex = 0;; ++outputIndex)
        {
            winrt::com_ptr<IDXGIOutput> output;
            const HRESULT outputResult = adapter->EnumOutputs(outputIndex, output.put());
            if (outputResult == DXGI_ERROR_NOT_FOUND)
            {
                break;
            }
            winrt::check_hresult(outputResult);

            DXGI_OUTPUT_DESC description{};
            winrt::check_hresult(output->GetDesc(&description));
            if (description.Monitor == monitor)
            {
                return adapter;
            }
        }
    }

    throw std::runtime_error("Non è stato trovato l'adattatore grafico del monitor selezionato.");
}

QString webcamWgcHresultMessage(const winrt::hresult_error& error)
{
    return QString::fromWCharArray(error.message().c_str());
}

void webcamWgcPostCaptureError(WebcamWindowCapture* receiver, const QString& message)
{
    QMetaObject::invokeMethod(receiver, [receiver, message]() {
        Q_EMIT receiver->captureError(message);
    }, Qt::QueuedConnection);
}

QImage webcamWgcCopySurfaceToImage(
    const winrt::com_ptr<ID3D11Device>& device,
    const winrt::com_ptr<ID3D11DeviceContext>& context,
    const winrt::com_ptr<IDXGISurface>& surface,
    winrt::com_ptr<ID3D11Texture2D>& stagingTexture,
    QSize& stagingSize)
{
    DXGI_SURFACE_DESC surfaceDescription{};
    winrt::check_hresult(surface->GetDesc(&surfaceDescription));

    if (surfaceDescription.Width == 0 || surfaceDescription.Height == 0)
    {
        return {};
    }

    if (surfaceDescription.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
        surfaceDescription.Format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
    {
        throw std::runtime_error("Windows Graphics Capture ha restituito un formato pixel non supportato.");
    }

    const QSize frameSize(static_cast<int>(surfaceDescription.Width),
                          static_cast<int>(surfaceDescription.Height));

    if (!stagingTexture || stagingSize != frameSize)
    {
        D3D11_TEXTURE2D_DESC description{};
        description.Width = surfaceDescription.Width;
        description.Height = surfaceDescription.Height;
        description.MipLevels = 1;
        description.ArraySize = 1;
        description.Format = surfaceDescription.Format;
        description.SampleDesc.Count = 1;
        description.SampleDesc.Quality = 0;
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        description.MiscFlags = 0;

        stagingTexture = nullptr;
        winrt::check_hresult(device->CreateTexture2D(
            &description, nullptr, stagingTexture.put()));
        stagingSize = frameSize;
    }

    const auto sourceResource = surface.as<ID3D11Resource>();
    context->CopyResource(stagingTexture.get(), sourceResource.get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    winrt::check_hresult(context->Map(
        stagingTexture.get(), 0, D3D11_MAP_READ, 0, &mapped));

    QImage image(static_cast<const uchar*>(mapped.pData),
                 frameSize.width(),
                 frameSize.height(),
                 static_cast<qsizetype>(mapped.RowPitch),
                 QImage::Format_ARGB32);
    QImage ownedImage = image.copy();
    context->Unmap(stagingTexture.get(), 0);

    return ownedImage;
}
}

WebcamWindowCapture::WebcamWindowCapture(QObject* parent) :
    QObject(parent)
{
}

WebcamWindowCapture::~WebcamWindowCapture()
{
    stop();
}

QList<WebcamCaptureWindow> WebcamWindowCapture::enumerateWindows()
{
    struct EnumerationContext
    {
        QList<WebcamCaptureWindow> windows;
        DWORD currentProcessId = GetCurrentProcessId();
    } context;

    EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
        auto* context = reinterpret_cast<EnumerationContext*>(parameter);

        // WGC captures a top-level HWND directly. Keep visible app windows
        // even when an application uses a custom caption or no caption text.
        if (!IsWindow(window) ||
            !IsWindowVisible(window) ||
            IsIconic(window) ||
            window == GetShellWindow())
        {
            return TRUE;
        }

        DWORD processId = 0;
        GetWindowThreadProcessId(window, &processId);
        if (processId == 0 || processId == context->currentProcessId)
        {
            return TRUE;
        }

        RECT rectangle{};
        if (!GetWindowRect(window, &rectangle) ||
            rectangle.right <= rectangle.left ||
            rectangle.bottom <= rectangle.top)
        {
            return TRUE;
        }

        std::wstring title;
        const int titleLength = GetWindowTextLengthW(window);
        if (titleLength > 0)
        {
            title.resize(static_cast<size_t>(titleLength) + 1);
            const int copied = GetWindowTextW(
                window, title.data(), static_cast<int>(title.size()));
            if (copied > 0)
            {
                title.resize(static_cast<size_t>(copied));
            }
            else
            {
                title.clear();
            }
        }

        wchar_t classBuffer[256]{};
        const int classLength = GetClassNameW(window, classBuffer, 256);
        const QString className = classLength > 0
            ? QString::fromWCharArray(classBuffer, classLength).trimmed()
            : QString();

        QString processName;
        HANDLE process = OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
        if (process)
        {
            std::wstring processPath(32768, L'\0');
            DWORD pathLength = static_cast<DWORD>(processPath.size());
            if (QueryFullProcessImageNameW(
                    process, 0, processPath.data(), &pathLength))
            {
                processPath.resize(static_cast<size_t>(pathLength));
                const size_t backslashSeparator = processPath.find_last_of(static_cast<wchar_t>(0x5C));
                const size_t slashSeparator = processPath.find_last_of(L'/');
                const size_t separator = backslashSeparator == std::wstring::npos
                    ? slashSeparator
                    : slashSeparator == std::wstring::npos
                        ? backslashSeparator
                        : std::max(backslashSeparator, slashSeparator);
                processName = QString::fromStdWString(
                    processPath.substr(separator == std::wstring::npos ? 0 : separator + 1));
            }
            CloseHandle(process);
        }

        QString displayName = QString::fromStdWString(title).trimmed();
        const bool explorerWindow =
            processName.compare(QStringLiteral("explorer.exe"), Qt::CaseInsensitive) == 0 &&
            (className.compare(QStringLiteral("CabinetWClass"), Qt::CaseInsensitive) == 0 ||
             className.compare(QStringLiteral("ExploreWClass"), Qt::CaseInsensitive) == 0);

        if (explorerWindow && displayName.isEmpty())
        {
            displayName = QObject::tr("Esplora file");
        }
        else if (displayName.isEmpty())
        {
            if (!processName.isEmpty() && !className.isEmpty())
            {
                displayName = QStringLiteral("%1 — %2").arg(processName, className);
            }
            else if (!processName.isEmpty())
            {
                displayName = processName;
            }
            else if (!className.isEmpty())
            {
                displayName = className;
            }
            else
            {
                displayName = QObject::tr("Finestra senza titolo (PID %1)").arg(processId);
            }
        }

        WebcamCaptureWindow entry;
        entry.handle = reinterpret_cast<quintptr>(window);
        entry.title = displayName;
        context->windows.append(std::move(entry));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&context));

    const HWND foregroundWindow = GetForegroundWindow();
    std::stable_sort(context.windows.begin(), context.windows.end(),
        [foregroundWindow](const WebcamCaptureWindow& left,
                           const WebcamCaptureWindow& right) {
            const bool leftIsForeground =
                reinterpret_cast<HWND>(left.handle) == foregroundWindow;
            const bool rightIsForeground =
                reinterpret_cast<HWND>(right.handle) == foregroundWindow;
            if (leftIsForeground != rightIsForeground)
            {
                return leftIsForeground;
            }
            return left.title.compare(right.title, Qt::CaseInsensitive) < 0;
        });

    return context.windows;
}
bool WebcamWindowCapture::start(quintptr windowHandle, QString* errorMessage)
{
    stop();

    const HWND window = reinterpret_cast<HWND>(windowHandle);
    if (!window || !IsWindow(window) || !IsWindowVisible(window) || IsIconic(window))
    {
        if (errorMessage)
        {
            *errorMessage = tr("La finestra selezionata non è più disponibile oppure è minimizzata.");
        }
        return false;
    }

    auto startupPromise = std::make_shared<std::promise<QString>>();
    std::future<QString> startupResult = startupPromise->get_future();
    m_running.store(true);

    m_captureThread = std::thread([this, window, startupPromise]() {
        bool apartmentInitialized = false;
        bool startupCompleted = false;

        try
        {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            apartmentInitialized = true;

            const auto adapter = webcamWgcAdapterForWindow(window);
            winrt::com_ptr<ID3D11Device> d3dDevice;
            winrt::com_ptr<ID3D11DeviceContext> d3dContext;
            D3D_FEATURE_LEVEL featureLevel{};

            // Use the GPU driving the selected window's monitor. This avoids
            // cross-adapter capture failures on systems with hybrid graphics.
            const HRESULT deviceResult = D3D11CreateDevice(
                adapter.get(),
                D3D_DRIVER_TYPE_UNKNOWN,
                nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                nullptr,
                0,
                D3D11_SDK_VERSION,
                d3dDevice.put(),
                &featureLevel,
                d3dContext.put());
            winrt::check_hresult(deviceResult);

            auto dxgiDevice = d3dDevice.as<IDXGIDevice>();
            winrt::com_ptr<IInspectable> inspectableDevice;
            winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
                dxgiDevice.get(), inspectableDevice.put()));
            const auto captureDevice = inspectableDevice.as<IDirect3DDevice>();

            const auto activationFactory =
                winrt::get_activation_factory<GraphicsCaptureItem>();
            const auto interopFactory = activationFactory.as<IGraphicsCaptureItemInterop>();
            GraphicsCaptureItem captureItem{nullptr};
            winrt::check_hresult(interopFactory->CreateForWindow(
                window,
                winrt::guid_of<GraphicsCaptureItem>(),
                winrt::put_abi(captureItem)));

            auto frameSize = captureItem.Size();
            if (frameSize.Width <= 0 || frameSize.Height <= 0)
            {
                throw std::runtime_error("Windows non ha restituito dimensioni valide per la finestra selezionata.");
            }

            const auto pixelFormat = DirectXPixelFormat::B8G8R8A8UIntNormalized;
            auto framePool = Direct3D11CaptureFramePool::CreateFreeThreaded(
                captureDevice, pixelFormat, 2, frameSize);
            auto captureSession = framePool.CreateCaptureSession(captureItem);
            captureSession.StartCapture();

            startupPromise->set_value(QString());
            startupCompleted = true;

            winrt::com_ptr<ID3D11Texture2D> stagingTexture;
            QSize stagingSize;
            auto nextFrameTime = std::chrono::steady_clock::now();

            while (m_running.load())
            {
                if (!IsWindow(window))
                {
                    throw std::runtime_error("La finestra condivisa è stata chiusa.");
                }

                auto frame = framePool.TryGetNextFrame();
                if (!frame)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(4));
                    continue;
                }

                const auto now = std::chrono::steady_clock::now();
                if (now < nextFrameTime)
                {
                    continue;
                }
                nextFrameTime = now + std::chrono::milliseconds(33);

                const auto contentSize = frame.ContentSize();
                if (contentSize.Width <= 0 || contentSize.Height <= 0)
                {
                    continue;
                }

                if (contentSize.Width != frameSize.Width ||
                    contentSize.Height != frameSize.Height)
                {
                    frameSize = contentSize;
                    framePool.Recreate(captureDevice, pixelFormat, 2, frameSize);
                    stagingTexture = nullptr;
                    stagingSize = {};
                    continue;
                }

                const auto surface = frame.Surface();
                const auto dxgiAccess = surface.as<IDirect3DDxgiInterfaceAccess>();
                winrt::com_ptr<IDXGISurface> dxgiSurface;
                winrt::check_hresult(dxgiAccess->GetInterface(
                    winrt::guid_of<IDXGISurface>(), dxgiSurface.put_void()));

                const QImage image = webcamWgcCopySurfaceToImage(
                    d3dDevice, d3dContext, dxgiSurface, stagingTexture, stagingSize);
                if (!image.isNull())
                {
                    QMetaObject::invokeMethod(this, [this, image]() {
                        Q_EMIT frameCaptured(image);
                    }, Qt::QueuedConnection);
                }
            }

            captureSession.Close();
            framePool.Close();
        }
        catch (const winrt::hresult_error& error)
        {
            const QString message = webcamWgcHresultMessage(error);
            m_running.store(false);
            if (!startupCompleted)
            {
                startupPromise->set_value(message);
            }
            else
            {
                webcamWgcPostCaptureError(this, message);
            }
        }
        catch (const std::exception& error)
        {
            const QString message = QString::fromLocal8Bit(error.what());
            m_running.store(false);
            if (!startupCompleted)
            {
                startupPromise->set_value(message);
            }
            else
            {
                webcamWgcPostCaptureError(this, message);
            }
        }
        catch (...)
        {
            const QString message = tr("Errore imprevisto durante la cattura Windows Graphics Capture.");
            m_running.store(false);
            if (!startupCompleted)
            {
                startupPromise->set_value(message);
            }
            else
            {
                webcamWgcPostCaptureError(this, message);
            }
        }

        if (apartmentInitialized)
        {
            winrt::uninit_apartment();
        }
    });

    const QString startupError = startupResult.get();
    if (!startupError.isEmpty())
    {
        m_running.store(false);
        if (m_captureThread.joinable())
        {
            m_captureThread.join();
        }
        if (errorMessage)
        {
            *errorMessage = startupError;
        }
        return false;
    }

    return true;
}

void WebcamWindowCapture::stop()
{
    m_running.store(false);
    if (m_captureThread.joinable())
    {
        m_captureThread.join();
    }
}

bool WebcamWindowCapture::isRunning() const noexcept
{
    return m_running.load();
}
